// ============================================================================
// FICHIER       : DFTA289_0001.ino
// DATE / HEURE  : 23/12/2026 (Europe/Paris)
// BASE          : Good0002_LightBox_TopTrame.ino (Cœur Vidéo / Synchro / DAC)
// OBJET         : Démonstration pédagogique vidéo (avec potentiomètre Vtalon) :
//                 1. DC Restorer ACTIF (AOP interne Nano R4 + diode D3 1N4148)
//                    verrouillant le fond des tops de synchro à Vtalon
//                 2. Suivi dynamique de Vtalon en temps réel via A6
//                 3. Extraction des tops de synchro (Trigger de Schmitt adaptatif)
//                 4. Suivi du palier de noir (Back Porch) & génération tension
//                    de rabotage sur le DAC (A0) -> INA132UA (-In)
//
// BROCHAGE NANO R4 (Schéma Sheet_4 + strap TALON <-> A6) :
//   - A0       : Sortie DAC tension de rabotage -> INA132UA (broche 2, -In)
//   - A1/A2/A3 : AOP interne actif (A1=+In TALON, A2=-In Vidéo, A3=Out -> D3)
//   - A6       : Lecture dynamique de Vtalon (strap A1 <-> A6 / potentiomètre)
//   - D10      : Sortie Synch (créneaux de synchro extraits, TP7)
//   - D12      : Sortie témoin signal vidéo conforme
// ============================================================================

#include <OPAMP.h>

// 0 = Temps réel pur (obligatoire pour ne pas ralentir l'échantillonnage ADC)
// 1 = Affichage diagnostic sur le Moniteur Série (toutes les 500 ms)
#define DEBUG_SERIAL 0

// --- BROCHES VIDEO, TALON & SYNCHRO ---
const int PIN_SEUIL_DAC  = A0; // Sortie DAC directe -> INA132UA (-In)
const int PIN_LECTURE_A6 = A6; // Lecture dynamique de Vtalon (strap A1 <-> A6)
const int PIN_VIDEO_A2   = A2; // Entrée vidéo restaurée (point commun C13 / D3 / -In)
const int PIN_SYNCH_OUT  = 10; // Broche D10 : Sortie Synch (créneaux extraits)
const int PIN_DIAG_D12   = 12; // Broche D12 : Témoin signal vidéo conforme

// --- PARAMETRES VIDEO AUTO-CALIBRES (IDENTIQUES Good0002) ---
int talonPoints      = 835; // Initialisé au démarrage puis suivi en continu via A6
int seuilSynchBas    = 931; // Recalculé dynamiquement dans loop() (40% du puits)
int seuilSynchHaut   = 991; // Recalculé dynamiquement dans loop() (65% du puits)

const int PUITS_MIN_PTS    = 80;  // ~100 mV (profondeur minimale valide du top)
const int PUITS_MAX_PTS    = 450; // ~550 mV (profondeur maximale valide du top)
const int MARGE_RABOT_PTS  = 16;  // ~20 mV au-dessus du palier de noir

const unsigned long BLANKING_US       = 1500; // Masquage anti-rebond après front
const unsigned long MIN_SYNC_WIDTH_US = 50;   // Largeur minimale d'un top valide
const unsigned long DELAI_PORCH_US    = 4;    // Délai de mesure sur le Back Porch

// --- VARIABLES EXTRACTION SYNCHRO & NIVEAU DE NOIR ---
bool schmittState = false;
bool attenteBackPorch = false;
unsigned long debutSynchroTime = 0;
unsigned long finSynchroTime = 0;
unsigned long lastTalonReadMs = 0;

int profondeurPuitsLiss = 240; // Valeur initiale (~290 mV), s'adapte au signal
int dernierSeuilDAC = 0;

// --- DIAGNOSTICS QUALITE VIDEO ---
unsigned long totalEchantillons = 0;
unsigned long echantillonsSousNoir = 0;
unsigned long debutFenetreDiag = 0;
bool defautInversion = false;
bool defautAmplitude = true;
bool signalConforme  = false;

#if DEBUG_SERIAL
unsigned long lastPrintTime = 0;
#endif

// ============================================================================
// SETUP
// ============================================================================
void setup() {
#if DEBUG_SERIAL
  Serial.begin(115200);
  while (!Serial && millis() < 3000);
#endif

  // Configuration des broches numériques
  pinMode(PIN_SYNCH_OUT, OUTPUT);
  pinMode(PIN_DIAG_D12, OUTPUT);

  digitalWrite(PIN_SYNCH_OUT, LOW);
  digitalWrite(PIN_DIAG_D12, LOW);

  // Résolution 12 bits (0 à 4095 pour 0 à 5,0 V -> ~1,22 mV / pas)
  analogReadResolution(12);
  analogWriteResolution(12);

  // 1. Démarrage de l'AOP interne en mode haute vitesse (DC Restorer actif)
  bool aopDemarre = OPAMP.begin(OPAMP_SPEED_HIGHSPEED);

  // 2. Vérification : si le démarrage a échoué, on bloque le programme par sécurité
  if (!aopDemarre) {
#if DEBUG_SERIAL
    Serial.println("ERREUR : Echec demarrage AOP interne !");
#endif
    while (1);
  }

  // Lecture initiale de Vtalon via le strap A1 <-> A6
  long sommeA6 = 0;
  for (int i = 0; i < 16; i++) {
    sommeA6 += analogRead(PIN_LECTURE_A6);
    delayMicroseconds(50);
  }
  talonPoints = (int)(sommeA6 >> 4);
}

// ============================================================================
// LOOP TEMPS REEL
// ============================================================================
void loop() {
  unsigned long now = micros();
  unsigned long nowMs = millis();

  // 0. Suivi en direct de Vtalon sur A6 (toutes les 10 ms pour démo potentiomètre)
  if (nowMs - lastTalonReadMs >= 10) {
    lastTalonReadMs = nowMs;
    int lectureA6 = analogRead(PIN_LECTURE_A6);
    // Lissage léger (moyenne glissante 3/4 + 1/4) pour éviter le bruit du potentiomètre
    talonPoints = ((talonPoints * 3) + lectureA6) >> 2;
  }

  // 1. Extraction synchro auto-adaptative (Trigger de Schmitt à 40% et 65% du puits)
  seuilSynchBas  = talonPoints + ((profondeurPuitsLiss * 40) / 100);
  seuilSynchHaut = talonPoints + ((profondeurPuitsLiss * 65) / 100);

  int valVideo = analogRead(PIN_VIDEO_A2);

  if (!schmittState) {
    // Détection du front descendant du top de synchro
    if ((valVideo <= seuilSynchBas) && ((now - debutSynchroTime) > BLANKING_US)) {
      schmittState = true;
      debutSynchroTime = now;
      digitalWrite(PIN_SYNCH_OUT, HIGH);
    }
  } else {
    // Détection du front montant (fin du top de synchro)
    if ((valVideo >= seuilSynchHaut) && ((now - debutSynchroTime) >= MIN_SYNC_WIDTH_US)) {
      schmittState = false;
      digitalWrite(PIN_SYNCH_OUT, LOW);
      finSynchroTime = now;
      attenteBackPorch = true;
    }
  }

  // 2. Suivi asymétrique du niveau de noir (mesure sur le Back Porch)
  if (attenteBackPorch && ((now - finSynchroTime) >= DELAI_PORCH_US)) {
    attenteBackPorch = false;
    int profondeurInstantanee = valVideo - talonPoints;

    if (profondeurInstantanee >= PUITS_MIN_PTS && profondeurInstantanee <= PUITS_MAX_PTS) {
      if (profondeurInstantanee < profondeurPuitsLiss) {
        // Descente rapide si l'amplitude diminue
        profondeurPuitsLiss = ((profondeurPuitsLiss * 3) + profondeurInstantanee) >> 2;
      } else {
        // Remontée lente (filtre anti-bruit)
        static byte diviseurMontee = 0;
        if (++diviseurMontee >= 32) {
          diviseurMontee = 0;
          profondeurPuitsLiss += 1;
        }
      }
    }
  }

  // Calcul de la tension de rabotage : Talon + Profondeur du puits + Marge de sécurité
  int seuilNoirExact = talonPoints + profondeurPuitsLiss + MARGE_RABOT_PTS;

  // 3. Diagnostics qualité vidéo (fenêtre glissante de 250 ms)
  totalEchantillons++;
  if (valVideo <= seuilNoirExact) echantillonsSousNoir++;

  if (nowMs - debutFenetreDiag >= 250) {
    debutFenetreDiag = nowMs;
    defautAmplitude = !(profondeurPuitsLiss >= PUITS_MIN_PTS && profondeurPuitsLiss <= PUITS_MAX_PTS);

    if (totalEchantillons > 0) {
      int pourcentageBas = (int)((echantillonsSousNoir * 100UL) / totalEchantillons);
      defautInversion = (pourcentageBas > 55);
    }

    signalConforme = (!defautInversion && !defautAmplitude);
    digitalWrite(PIN_DIAG_D12, signalConforme ? HIGH : LOW);

    totalEchantillons = 0;
    echantillonsSousNoir = 0;
  }

  // 4. Génération de la tension de rabotage sur le DAC (A0 -> INA132UA -In)
  //    En cas de défaut d'inversion vidéo, le DAC monte à 4095 (5V) par sécurité.
  int cibleDAC = defautInversion ? 4095 : constrain(seuilNoirExact, 0, 4095);
  if (abs(cibleDAC - dernierSeuilDAC) > 2) {
    dernierSeuilDAC = cibleDAC;
    analogWrite(PIN_SEUIL_DAC, cibleDAC);
  }

#if DEBUG_SERIAL
  if (nowMs - lastPrintTime >= 500) {
    lastPrintTime = nowMs;
    Serial.print("A6 (Vtalon): "); Serial.print(talonPoints);
    Serial.print(" pts | Puits: "); Serial.print(profondeurPuitsLiss);
    Serial.print(" pts | DAC (A0): "); Serial.print(dernierSeuilDAC);
    Serial.println(signalConforme ? " pts [CONFORME]" : " pts [DEFAUT]");
  }
#endif
}

