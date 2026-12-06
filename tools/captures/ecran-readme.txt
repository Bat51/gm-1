# SPDX-License-Identifier: GPL-3.0-only
# Capture d'ecran du README et de firmware.json (docs/img/ecran.png), dans le simulateur :
#   ./build.sh --host && app/build/host/gm1_host tools/captures/ecran-readme.txt app/build/captures
# Teinte verte, un orchestre GM sur les 16 canaux, plusieurs canaux qui jouent, canal du clavier 1.
wait 1500
tap GLO
wait 300
turn SELECT 1
wait 50
turn PRESET 1
wait 300
tap GLO
wait 1300
# programmes (0-based) : piano, basse au doigt, cordes, trompette, sax tenor, flute, guitare nylon, orgue, lead
# scie, (batterie), choeur, vibraphone, pad chaud, cor, harpe, violoncelle
midi C0 00
midi C1 21
midi C2 30
midi C3 38
midi C4 42
midi C5 49
midi C6 18
midi C7 10
midi C8 51
midi CA 34
midi CB 0B
midi CC 59
midi CD 3C
midi CE 2E
midi CF 2A
wait 1800
midi 90 3C 70
midi 90 40 60
midi 90 43 60
midi 91 24 7F
midi 92 48 50
midi 92 4C 50
midi 93 4F 40
midi 94 46 60
midi 95 54 50
midi 96 37 50
midi 9E 3E 50
midi 97 30 30
midi 99 24 7F
midi 99 2A 60
midi 9A 43 40
midi 9C 3C 30
midi 9F 30 50
wait 120
shot ecran.png
