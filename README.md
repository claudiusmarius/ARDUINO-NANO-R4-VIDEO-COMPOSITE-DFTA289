# ARDUINO-NANO-R4-VIDEO-COMPOSITE-DFTA289

README.md — DFTA289_000 (Traitement Vidéo Composite NBTV / Nano R4)

Traitement du Signal Vidéo Composite — Maquette Pédagogique (DFTA289_000)

Ce dépôt contient le code source épuré et la documentation technique d'une chaîne de traitement analogique et numérique pour signal vidéo composite basse définition (télévision mécanique 32 lignes — standard NBTVA, 12,5 images/seconde), articulée autour d'un Arduino Nano R4.
L'objectif de cette maquette est d'isoler le bloc d'entrée vidéo (hors asservissement moteur / DPLL) afin d'extraire proprement les tops de synchronisation et de produire une vidéo utile « rabotée » (calée à 0 V sur le niveau de noir).

Architecture matérielle de la maquette

La chaîne de traitement repose sur la combinaison des périphériques analogiques intégrés au microcontrôleur Renesas RA4M1 (Arduino Nano R4) et de deux étages externes :
1. Génération du Talon (Vtalon) :
	• Configuration nominale : Pont diviseur 3,9 kΩ / 1 kΩ filtré par 10 µF (Vtalon ≈ 1,02 V).
	• Configuration démonstration : Résistance série 15 kΩ + potentiomètre 10 kΩ permettant de faire varier Vtalon entre 0 V et 2,0 V en temps réel.
2. DC Restorer actif (verrouillage du fond des tops de synchro) :
	• Condensateur de liaison C13 (1 µF) et résistance de fuite R25 (470 kΩ).
	• AOP interne haute vitesse du Nano R4 (A1 = +In Vtalon, A2 = -In Vidéo, A3 = Sortie) associé à une diode 1N4148 (D3), compensant automatiquement la chute de tension directe de la diode.
3. Étage suiveur d'isolement :
	• LT1006 monté en suiveur (G = 1) sur la maquette pour préserver la haute impédance du réseau R25 / C13 (remplacé par l'un des quatre canaux d'un quadruple AOP sur le PCB définitif).
4. Soustraction analogique (rabotage au niveau du noir) :
	• INA132UA (boîtier SOIC-8, gain unitaire G = 1 avec résistances internes appairées au laser à ±0,01 %), alimenté en monotension 0 V / +5 V.
	• Soustrait la tension continue issue du DAC 12 bits (A0) à la vidéo restaurée, éliminant tout ce qui se situe sous le niveau de noir (talon + impulsions de synchro) pour délivrer en sortie (broche 6) la vidéo utile démarrant à 0 V.

Brochage de l'Arduino Nano R4


Broche Nano R4	Fonction	Connexion
A0 (DAC)
	Sortie tension de rabotage (12 bits)	Entrée -In (broche 2) de l'INA132UA
A1 (OPAMP +)
	Entrée non-inverseuse AOP interne	Nœud TALON (Vtalon)
A2 (OPAMP - / ADC)
	Entrée inverseuse AOP + mesure vidéo (12 bits)	Signal vidéo restauré (TP6) & entrée + du LT1006
A3 (OPAMP OUT)
	Sortie AOP interne	Anode de la diode D3 (1N4148)
A6 (ADC)
	Lecture temps réel de Vtalon	Strap relié au nœud TALON (A1)
D10
	Sortie numérique synchro extraite (0 / 5 V)	Point test TP7 (créneaux de synchro)
D12
	Témoin numérique de conformité du signal	HIGH si amplitude et polarité vidéo valides

Brochage de l'Arduino Nano R4Exporter vers Sheets

Fonctionnement du firmware (DFTA289_000.ino)

Le programme fonctionne en boucle temps réel sans blocage (#define DEBUG_SERIAL 0 par défaut) :
• Configuration haute résolution (setup) : Passage de l'ADC et du DAC en 12 bits (0 à 4095, soit ~1,22 mV/pas sous 5 V) et démarrage de l'AOP interne en mode haute vitesse (OPAMP.begin(OPAMP_SPEED_HIGHSPEED)).
• Suivi dynamique du Talon : Échantillonnage lissé de Vtalon sur A6 toutes les 10 ms pour accompagner les variations du potentiomètre en direct.
• Extraction de synchro auto-adaptative : Trigger de Schmitt logiciel calculant dynamiquement ses seuils bas (40 %) et haut (65 %) en fonction de la profondeur mesurée du puits de synchro.
• Suivi du Back Porch & consigne DAC : Mesure du niveau de noir 4 µs après chaque front montant de fin de synchro, filtrage asymétrique (attaque rapide / relâchement lent pour rejeter les parasites), ajout d'une marge de sécurité (~20 mV) et mise à jour du DAC sur A0 avec une hystérésis de 2 bits.

Prérequis logiciels

• IDE Arduino (2.x recommandé)
• Core Arduino UNO R4 Boards installé via le Gestionnaire de cartes (inclut nativement la bibliothèque <OPAMP.h>).
