# Journal des versions

## 0.6.1 (2026-12-07)

Correctif : trois instruments FluidR3 collés à gauche (signalé sur GitHub, issue #1).

- 17 Drawbar Organ, 64 Synth Brass 2 et 100 Atmosphere sonnaient à gauche (K2 ne les ramenait qu'au centre) : ce
  sont des paires stéréo dans FluidR3_GM, mais le lien entre leurs deux échantillons y est absent, et le convertisseur
  ne gardait que la moitié gauche avec son panoramique. `tools/sf2_to_eas.py` reconnaît maintenant la paire par le type
  complémentaire (gauche / droite) des échantillons ; les deux moitiés sont mélangées, au centre (écart gauche / droite
  mesuré : +23,2 / +21,8 / +7,1 dB avant, moins de 1 dB après).
- La banque d'appoint est reconstruite : les 20 autres instruments sont inchangés à l'oreille (niveau à 0,5 dB près,
  spectre à 0,25 dB près ; la conversion n'est pas reproductible à l'octet près d'un environnement à l'autre).
- La région de ressources change : une mise à jour par le hub ou par le paquet `.fwsc` l'écrit ; avec M-Flasher,
  réécrire `gm1-0.6.1-res.bin` (sinon `BANK SONIVOX`).
- Outils : `tools/banque_appoint.sh` affiche ses journaux avec `tail -n` (la syntaxe `tail -2` est refusée par les
  coreutils récents).

## 0.6 (2026-12-07)

Choix du son de chaque piste depuis l'appareil (demande #1 sur GitHub).

- Page principale : la molette PRESET fait défiler les 128 programmes GM de la piste du clavier (choisie par
  ALGORITHM), en boucle ; l'écran affiche « PROGRAM 41 VIOLIN » et le grand titre suit. La page Réglages garde PRESET
  pour ses valeurs.
- Comportement General MIDI : un choix fait à la main agit comme un Program Change reçu sur le canal. Un Program Change
  du fichier reprend la main, GM System On et GM reset (EDIT tenu) remettent le piano ; rien n'est conservé à
  l'extinction. Canal 10 : la batterie, PRESET sans effet (message « DRUMS »).
- Tests : `gmctl_test` (5 essais du pas de programme), scénario `app/tests/preset.txt` dans le simulateur.

## 0.5.1 (2026-11-25)

Correctif du filtre résonant : salves de bruit dans l'aigu.

- Le filtre de voix d'origine de Sonivox (`WT_VoiceFilter`) ne bornait pas sa sortie : un programme résonant joué
  dans l'aigu dépassait 16 bits, la valeur repliée repartait dans l'état du filtre et donnait des salves de bruit
  (entendues sur la flûte aiguë du riff de « Gimme gimme gimme », ABBA, notes 98 à 101). La sortie est maintenant
  saturée, comme Polly le faisait déjà pour le filtre déplacé par CC74 / CC71.
- Programmes concernés : 24 Accordéon tango, 73 Piccolo, 74 Flûte, 80 Ocarina, 83 Calliope, 89 Pad New Age (à partir
  des notes 94-98) ; marginalement 5, 39, 40, 55, 59, 88, 109, 122 (quelques échantillons).
- Les programmes et notes qui ne débordaient pas sont inchangés à l'octet près (le bornage ne joue qu'au-delà de
  16 bits). La région de ressources est identique à celle de la 0.5.
- Test : `gm_test` (flûte, note 98 seule : aucun saut de repliement).

## 0.5 (2026-11-25)

Phase 4 : banque hybride, 128 instruments GM distincts.

- 23 instruments remplacés par des échantillons de GeneralUser GS v2.0.3 (S. Christian Collins) et de FluidR3_GM
  (Frank Wen, MIT), choisis à l'oreille instrument par instrument : ceux qui craquaient (3 Electric Grand, 7
  Harpsichord, 17 Drawbar Organ, 20 Church Organ, 61 French Horn, 71 Bassoon, 81 Square Lead) et ceux qui manquaient,
  doublaient un autre ou sonnaient faux (14, 42, 43, 44, 47, 55, 64, 69, 75, 78, 94, 97, 100, 119, 122, 124). Les 15
  Tubular Bells, 59 Tuba et 65 Soprano Sax gardent le son Sonivox.
- Les 105 autres programmes et la batterie sont inchangés, à l'échantillon près.
- Les échantillons sont dans la région de ressources du paquet et dans le firmware ; région absente, abîmée ou d'une
  autre construction : retour aux sons Sonivox d'origine (comportement 0.4.1).
- Page Réglages, ligne VERSION : « BANK +23 » (banque d'appoint active) ou « BANK SONIVOX ».
- Démarrage : la vérification de la banque d'appoint (CRC de la région et de la section du firmware) prend 29 ms
  (mesuré sur l'appareil), plus celle de la région par fm1-base.
- Installation : M-Flasher (ou le hub) n'écrit que le firmware ; la région des sons s'écrit ensuite par USB-MIDI avec
  `python3 base/tools/fm1_resources.py app/build/gm1-0.5.1-res.bin` (mido et python-rtmidi requis ; le hub utilise
  `~/.local/share/fm1hub/venv`), et le FM-1 doit être redémarré pour que les nouveaux sons soient actifs (ligne
  BANK +23 de la page Réglages). Le hub fait les trois étapes en un clic.
- Marge de la zone application : emplacement de 581 564 o, environ 15,6 Ko libres.

## 0.4.1 (2026-11-24)

- Plus d'interface audio USB : le GM-1 ne se déclare plus comme carte son. Android le prenait pour
  un casque USB et lui envoyait ses sons système (son de verrouillage à l'extinction de l'écran),
  ce qui le faisait décrocher du bus USB jusqu'au rebranchement du câble. Le MIDI par USB, par
  Bluetooth et par la prise TRS est inchangé.

## 0.4 (2026-11-22)

Indicateur de batterie.

- En-tête : une petite pile dessinée en points tout à droite (après le témoin de port), « VOICES » au milieu ; 3 segments = 0 à 3 barres de la batterie
  du FM-1 ; une fiche à gauche de la pile quand l'USB alimente le FM-1 ; la pile clignote (1 s allumée, 1 s éteinte)
  quand la batterie est vide ; contour seul tant que la charge n'est pas lue.
- Le clignotement ne réveille pas l'écran, ne compte pas comme activité (la veille arrive à l'heure) et ne fait pas
  passer l'écran à la cadence active : seule la bande de l'icône change, une fois par seconde.
- Page Réglages : une ligne BATTERY (0/3 à 3/3, USB, -- avant la première lecture) ; les pieds de page descendent
  de huit points.

## 0.3 (2026-11-22)

Phase 3 : les molettes de mixage de la piste sélectionnée.

- K1 volume (0 à 200 % par pas de 5 %), K2 panoramique (-64 à +63), K3 réverbération (-127 à +127), K4 brillance
  (CC 74, -64 à +63) de la piste du clavier (celle en vidéo inverse, choisie avec ALGORITHM).
- Correction par-dessus le fichier : un CC du fichier en cours de morceau garde la correction ; tout revient au neutre
  sur GM System On, GM reset (EDIT tenu) et à l'extinction (jamais enregistré). Reset All Controllers garde les
  corrections.
- Écran : une ligne « NOM  VOL 70% » pendant 1,5 s à la place du nom du canal ; un repère à côté du numéro de toute
  piste corrigée. Les crans d'une même image donnent un seul envoi par molette. Sur la page Réglages, K1-K4 ne font rien.

## 0.2 (2026-11-22)

Phase 2 : un écran « LCD à matrice de points » et des touches lumineuses.

- Écran LCD virtuel de 120 x 120 points (rémanence, points visibles) ; 4 teintes : gris (défaut), vert, ambre, bleu.
- Page principale : nom du canal sélectionné en grand, 16 pistes sur deux colonnes avec barre d'activité et crête
  qui retombe, mini-oscilloscope de la sortie. Page Réglages dans le même style.
- Page Réglages : SELECT choisit la ligne (Bluetooth, Tint), PRESET change sa valeur ; la teinte est enregistrée
  avec les autres réglages (des réglages 0.1.1 prennent la teinte grise).
- Démarrage pixel-art (logo GM-1) et écran de veille après 60 s sans activité (affichage seulement ; la première note
  sonne et réveille ; l'horloge MIDI et l'Active Sensing ne réveillent pas).
- Touches lumineuses : les touches du canal sélectionné suivent les notes jouées (repli par octaves dans l'octave du
  milieu, canal 10 compris) ; elles s'éteignent au changement de canal, sur panique, sur GM reset et sur All Notes Off (CC 123) ou All Sound Off (CC 120) du canal du clavier.
- Son, polyphonie et commandes de la phase 1 inchangés.

## 0.1.1 (2026-11-22)

- GM reset (GM System On, EDIT tenu) appliqué en une seule entrée de la file du moteur : plus aucun message perdu
  quand un fichier enchaîne GM System On et ses réglages de départ (vérifié sur appareil : 20 GM On, DROP 0, OV 0).
- Compteur de messages perdus (DROP) sur la page Réglages.
- Enregistrement automatique des réglages 2 s après le dernier message, réverbération comprise.
- Licence GPL-3.0 ajoutée au dépôt.

## 0.1 (2026-11-22)

Première version : GM-1 transforme le FM-1 en module de sons General MIDI.

- Moteur Sonivox EAS : 128 sons GM et batterie (canal 10), 16 canaux, 24 voix avec baisse automatique de la
  polyphonie en cas de surcharge (plancher 8 voix).
- MIDI entrant par USB, Bluetooth LE et prise TRS ; GM System On et Master Volume par USB et Bluetooth (la prise TRS
  jette les SysEx dans fm1-base). Toutes les notes sont coupées quand un port est perdu.
- Écran des 16 canaux et pastilles USB / BLE / TRS ; clavier du FM-1 (ALGORITHM : canal, OCT- / OCT+ : octave),
  REC : panique, EDIT tenu 1 s : GM reset, GLO : page Réglages (Bluetooth, version, voix, CPU, mémoire),
  MASTER : volume. Réglages enregistrés automatiquement dans le silence, SAVE immédiat.
- Noms : USB « GM-1 FM1 » (M-Flasher ne trouve pas un appareil nommé « GM-1 »), Bluetooth « GM-1 XXXX ».
