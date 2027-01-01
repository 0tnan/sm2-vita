# Spider-Man 2 sur PS Vita — étude de faisabilité (2026-11-24)

## Verdict

**Pas de portage jouable par recompilation statique.** Le code du jeu recompilé
tournerait **environ 4 à 11 fois plus lentement** sur la Vita que sur la Xbox
d'origine. Même un portage natif parfait (décompilation complète) serait
**environ 1,6 à 2,4 fois plus lent** sur un cœur de Vita que sur le CPU de la
Xbox.

## Base de départ

- SM2-Recomp (Sir Symo) : code non publié, et sa licence interdit de le
  réutiliser dans un autre projet sans accord écrit → inutilisable.
- XboxRecomp (sp00nznet, MIT, v0.18.0) : outil générique, il tourne déjà sur
  arm64 (macOS/Linux, SDL2 + OpenGL). C'est la seule base possible.

## L'exécutable (iso/, analysé par bench/analyze_xbe.py)

- XDK 5849. D3D8, D3DX, XGRAPHC, XMV, DSOUND et DOLBY sont liés
  statiquement.
- .text : 3,86 Mo, environ 1,2 M d'instructions x86, environ 25 000
  fonctions (Burnout 3, la référence de XboxRecomp : 2,73 Mo, 22 000
  fonctions).
- SSE scalaire : 14,5 % ; x87 : 2 % ; opérande mémoire : 38 % ; push/pop :
  environ 13 % ; 20 500 sites d'appel indirect ; aucune instruction `lock`
  dans le code du jeu.

## Mesures (bench/)

Cinq fonctions « type jeu » (kernels.c) compilées en x86 (x87 et SSE),
recompilées par XboxRecomp, puis comparées au même code compilé nativement.
Résultats identiques partout (natif, recompilé, x86 émulé).

**Instructions exécutées** (Unicorn, chaîne vitasdk GCC 15.2 ciblant le
Cortex-A9 en Thumb-2, emu_count.py) :

| fonction | x86 d'origine | ARM natif | ARM recompilé | recompilé / x86 |
|---|---|---|---|---|
| particles_update (SSE) | 15 787 | 16 746 | 121 353 | 7,7× |
| boxes_overlap (SSE) | 5 502 | 8 437 | 12 776 | 2,3× |
| transform_points (SSE) | 10 593 | 22 037 | 166 790 | 15,7× |
| list_walk | 5 643 | 5 139 | 9 314 | 1,7× |
| hash_bytes | 49 162 | 40 980 | 98 393 | 2,0× |

- Code entier : environ 2× plus d'instructions. Code flottant : 5 à 16×,
  parce que les registres XMM vivent en mémoire (65 % de load/store).
- L'ARM natif exécute à peu près autant d'instructions que le x86.
- Sur le Mac (M1), le recompilé est en moyenne 1,7 à 2,5× plus lent :
  le M1 masque une grande partie du surcoût.

**Spécificités Vita**

- Le `__thread` de vitasdk est émulé (`__emutls_get_address`, environ 8
  appels par fonction recompilée) : il faut des globales simples.
- La disposition mémoire POSIX de XboxRecomp (mmap fixe, alias memfd,
  miroirs, adresses hautes 0x80010000/0xFD000000) n'existe pas sur Vita.
- L'interception MMIO passe par un décodeur d'instruction hôte, absent pour
  ARMv7.

## Estimation

temps Vita / temps Xbox ≈ E × (IPC P3 / IPC A9) × (733 MHz / 444 MHz)

- E (instructions ARM du recompilé / instructions x86) : 2,5 à 4,5 pour le
  mélange de Spider-Man 2 (surtout de l'entier, un peu de SSE). Rapport
  d'IPC supposé entre 1,0 et 1,5.
- Recompilation telle quelle : **4 à 11× plus lent** que la Xbox.
- Recompilateur optimisé pour ARM 32 bits (E entre 1,5 et 2) : 2,5 à 5×.
- Natif parfait : 1,6 à 2,4×.

Hypothèses non vérifiées : la charge CPU réelle du jeu sur Xbox, l'IPC
réel du Cortex-A9 sur ce code, la représentativité des fonctions de test.

## Mesure sur le vrai jeu (2026-11-25)

Notre recompilation (`sm2recomp/`, détails dans `sm2recomp/NOTES.md`) tourne
jusqu'en jeu sur le Mac. Chaque bloc de base y compte ses instructions x86.
En ville (tutoriel, balancement), à la cadence du jeu (30 images/s, synchro
vblank, rendu coupé pour ne mesurer que le CPU) :

| | valeur |
|---|---|
| instructions x86 par image, thread de jeu | 3,3 M (arrêt) à 3,7 M (balancement) |
| autres threads (son, DPC) | 0,02 à 0,3 M par image |
| part du code du jeu / de Direct3D | 84 % / 16 % |
| mélange dynamique | entier 77 %, SSE 21 %, x87 2 % |
| charge sur la Xbox (IPC P3 0,7 à 1,0) | **15 à 21 %** du CPU |

- E mesuré : le C généré pour tout le jeu, compilé pour le Cortex-A9
  (vitasdk GCC, Thumb-2, -O2, sans TLS), donne 6,2 instructions ARM par
  instruction x86, pondéré par ce qui s'exécute (rapport statique par
  fonction). Sur les micro-bancs, le statique surestime l'entier (~3 contre
  1,7–2) et sous-estime le SSE (6–7 contre 8–16) : avec 21 % de SSE, E
  dynamique ≈ 4 à 6, au-dessus des 2,5–4,5 supposés plus haut.
- Vita, recompilation telle quelle : 3,6 M × 4 à 6,2 = 14 à 22 M instructions
  ARM par image. À IPC 0,7 à 0,9 sur 444 MHz, il faut 1,1 à 2,1 cœurs pour
  le seul thread de jeu, qui ne se découpe pas. **Non viable à 30 images/s**,
  et même à 20 images/s il faudrait le meilleur cas.
- Recompilateur taillé pour ARM (E ≈ 1,5 à 2) : 5,4 à 7,2 M instructions,
  soit 40 à 70 % d'un cœur. **Viable côté CPU**, si un tel lifter existe :
  registres x86 dans des registres ARM, drapeaux calculés seulement quand ils
  servent, registres XMM dans les registres NEON.
- La charge Xbox mesurée (15 à 21 %) est dans la fourchette « ≤ 10–25 % » de
  l'estimation : SM2 a été conçu pour la PS2 (294 MHz) et laisse de la marge
  sur Xbox. C'est E, plus élevé que prévu, qui ferme la porte à la
  recompilation telle quelle.

Limites : une seule scène (tutoriel) ; les combats et les rues chargées
coûtent sans doute plus. Le GPU (NV2A → GXM) et le son ne sont pas comptés.

## Version PS2 (2026-11-25)

Même question sur la version PS2 (PAL, disque de l'utilisateur), mesurée
avec l'émulateur Play! instrumenté (détails : `ps2/NOTES.md`). En jeu sur le
toit du tutoriel :

| par image du jeu | Xbox (x86) | PS2 (EE, MIPS) |
|---|---|---|
| travail CPU principal | 3,3 à 3,7 M x86 | **1,2 à 1,3 M MIPS** |
| transformations des sommets | GPU (NV2A) | VU1 : 1,4 à 1,6 M paires |
| Vita, recompilation telle quelle | 1,1 à 2,1 cœurs | **0,3 à 0,75 cœur** |
| Vita, recompilateur soigné | 0,4 à 0,7 cœur | 0,15 à 0,3 cœur |

- Côté CPU principal, la PS2 est 3 à 4 fois moins chère : le MIPS se
  traduit mieux en ARM et l'EE délègue beaucoup au VU1. 80 % du temps EE est
  une boucle d'attente (un drapeau mis par une interruption).
- Le coût se déplace vers le VU1 et le GS : 35 microprogrammes VU1
  (31 000 paires) à exécuter sur un deuxième cœur (40 à 105 % d'un cœur avec
  un bon recompilateur VU → NEON) ou à réécrire en shaders GXM, et un GS
  (13 à 21 K triangles + ~1 000 sprites par image) à traduire en GXM.
- Verdict provisoire : la base PS2 rend le CPU **faisable même sans
  recompilateur sur mesure**, ce que la base Xbox ne permettait pas. Le
  risque principal devient le graphisme (VU1 + GS → GXM), pas encore mesuré.

### PS2, étape 2 : le graphisme (2026-11-25)

En ville (vue sur une rue, `STORY_MISSION=3` dans `GAME.INI`), par image :
EE 1,2 M instructions (inchangé), VU1 2 M paires, 31 K triangles, ~900
appels de dessin, ~550 changements d'état, 30 à 50 changements de cible de
rendu, ~9 M pixels couverts dont 68 % de primitives mélangées, 76 % de
textures à palette, aucune relecture GS→CPU. Détails : `ps2/NOTES.md`.

- Le VU1 devient la plus grosse charge de calcul : 45 à 135 % d'un cœur
  A9 avec un bon recompilateur VU → NEON, ou une réécriture en shaders des
  9 microprogrammes qui font 88 % du travail (~10 000 paires).
- Côté GPU, l'API se traduit bien (mélanges, palettes, pas de relecture).
  Le risque est le remplissage : ~9 M pixels par image, dont beaucoup en
  post-traitement par rendu vers texture, coûteux sur le GPU à tuiles de la
  Vita.
- Bilan : la base PS2 donne un CPU principal confortable, un VU1 difficile
  mais délimité (une poignée de microprogrammes) et un GPU dont la charge
  de remplissage devra être réduite. Faisable en théorie par une équipe
  motivée ; pas un portage « automatique ».

### PS2, étape 3 : coût réel du VU1 sur Cortex-A9 (2026-11-25)

Le microprogramme VU1 le plus utilisé (13 % du VU1 en ville) a été traduit
automatiquement en C + NEON, vérifié sur 40 exécutions capturées dans le jeu
(36 identiques à Play!), puis compilé pour la Vita et rejoué dans un
émulateur ARM : 7,1 instructions ARM par paire VU, soit 7 à 18 cycles A9
estimés. Le VU1 entier coûterait alors 0,85 à 2,4 cœurs ; un recompilateur
VU optimisé devrait descendre vers 0,3 à 0,55 cœur. La moitié des pixels de
la ville part dans une cible 256×256 de triangles plats additifs
(probablement des volumes de lumière), peu chère sur un GPU à tuiles.
Verdict inchangé : faisable en théorie, mais seulement avec un vrai
recompilateur VU1 (ou une réécriture des microprogrammes chauds) ; le
reste tient. Détails : `ps2/NOTES.md`, `ps2/vu/`.

### PS2, étape 4 : réécriture à la main du VU1 (2026-11-25)

Premier microprogramme réécrit à la main en C + NEON (0x0298, 13 % du VU1 en
ville : des boîtes orientées avec éclairage et brouillard). Mêmes résultats
que Play! sur 36 des 40 exécutions capturées (comme la traduction
automatique ; les 4 écarts viennent du minutage de Play!). Sur Cortex-A9 :
2,3 instructions ARM par paire VU au lieu de 7,1, soit 2,2 à 3,9 cycles
estimés. Si les 8 autres microprogrammes chauds suivent, le VU1 entier tient
dans 0,3 à 0,55 cœur : le portage redevient plausible côté processeur.
Détails : `ps2/NOTES.md` (étape 4), `ps2/vu/hand0298.c`.

Deuxième réécriture (même jour) : le groupe le plus lourd (22 % du VU1, des
bandes de triangles éclairées par 4 lumières), 40/40 exécutions identiques
sur ses trois points d'entrée, 2,0 à 3,6 cycles A9 par paire VU au lieu de
6,5 à 16. Avec 0x0298, 35 % du VU1 est réécrit ; au même rythme, le VU1
entier tiendrait dans 27 à 49 % d'un cœur.

Fin de l'étape 4 (2026-11-26) : les 7 groupes restants ont été réécrits par
quatre agents en parallèle (bâtiments, sols et eau avec découpeur,
personnages éclairés, volumes d'ombre…). 85 % du VU1 en ville est
maintenant écrit à la main, à 2,1 à 3,9 cycles A9 par paire VU en moyenne
pondérée. Avec le reste en traduction automatique, le VU1 entier tient
dans 32 à 76 % d'un cœur (24 à 52 % si le reste suit). Vérification :
Play!, comme le VU, arrondit vers zéro et borne les grands flottants ; en
le reproduisant, toutes les versions donnent les bits de Play! sur toutes
les exécutions capturées (sauf la version à la main de 0x0298, à cause
d'un détail du pipeline P de Play!). La Vita n'arrondira qu'au plus près :
des derniers bits différeront, sans effet visible attendu. Prochaines
grosses briques, rien ne tournant encore sur la console : recompilateur EE,
traduction GS → GXM, IOP/son.

Recompilateur EE (2026-11-26, `ps2/eerecomp`) : tout le programme (14 042
fonctions) traduit en C ; sur 131 appels de fonctions capturés dans Play!
en ville, 130 donnent exactement le même état et la même mémoire (le
dernier lit le matériel). Compilé pour la Vita et mesuré dans le modèle
A9 : 6,1 à 6,5 instructions ARM par instruction MIPS, soit **0,4 à 0,6
cœur** pour l'EE à 30 images/s. C'est le haut de la fourchette prévue ; avec
le VU1 (0,3 à 0,75 cœur), il reste environ un cœur pour le pilote GXM, le
son et l'IOP. Branché dans Play! (sur le Mac), le jeu tourne avec 99,9 % des
instructions EE en code natif et des images identiques au bit près à
celles de Play! seul (démarrage, écran titre, jeu en ville). Sur la vraie
Vita (banc `ps2/eerecomp/vita`), le code traduit donne les mêmes résultats
que Play! (130/131) mais coûte 1,15 à 1,5 cycle par instruction ARM au lieu
de ~1 : l'EE prendrait **55 à 70 % d'un cœur** à 30 images/s (caches
chauds), au lieu des 40 à 60 % du modèle. Mesuré à son tour sur la console
(`ps2/vu/vita`), le VU1 (versions réécrites à la main pour 85 % du travail)
donne les mêmes résultats que le modèle mais prend **79 à 93 % d'un cœur** à
30 images/s (66 à 78 % à 25), au lieu de 32 à 76 % : les instructions
vectorielles attendent leurs résultats plus longtemps que le modèle ne le
supposait. Avec l'EE sur un autre cœur, il reste un cœur pour le
graphisme, le son et l'IOP ; 30 images/s est à la limite, 25 tient, et
plusieurs leviers restent (réordonner le code vectoriel, confier une partie
du VU1 au GPU, réglages graphiques).

Levier 2 essayé sur la console (2026-11-27, `ps2/gpu`) : le plus gros
groupe de microprogrammes VU1 (22 % du VU1 en ville) devient un shader de
sommets GXM. Le GPU donne les mêmes sommets que la PS2 et n'y passe
qu'environ 0,1 ms de plus par image. Le CPU gagne **3,5 à 4,1 ms par
image** (10 à 12 % d'un cœur à 30 images/s), moitié sur le VU1, moitié sur
la future traduction GS → GXM, et la préparation des sommets n'est pas
encore optimisée. Le remplissage a été mesuré avec un vrai shader
(texture × couleur, comme le GS) :

- 320 à 400 Mpixels/s texturés, ~600 plats additifs ;
- les surfaces opaques cachées sont éliminées presque gratuitement.

Une image de la ville (9,1 M pixels au compte de la PS2) demanderait ~18 à
21 ms de GPU pour les pixels sur 33 ms, à une résolution proche de celle
de la PS2. 960×544 serait trop juste à 30 images/s.

Deuxième essai (2026-11-27, banc v4) :

- Le programme des boîtes (13 % du VU1) passe aussi sur le GPU, avec un
  résultat juste. Il ferait gagner ~5 ms de CPU par image. Mais le shader,
  tel quel, coûte ~6 ms au GPU : il faut l'alléger.
- Les ~50 changements de cible de rendu par image sont **le vrai
  obstacle** : chaque scène GXM coûte ~0,5 ms de GPU, même vide. Une image
  de ville synthétique prend 41 à 68 ms avec 52 changements, contre 19 à
  29 ms avec les mêmes dessins en 2 scènes. La traduction GS → GXM devra
  regrouper les dessins (~8 scènes au lieu de 52, si l'ordre du jeu le
  permet).

## Correction (2026-11-27) : une image du jeu, c'est 2 vblanks de travail

Toutes les mesures PS2 « par image » (étapes 2 à 9) ont été rapportées au
nombre de changements de `DISPFB`, qu'on croyait égal au nombre d'images du
jeu. En fait `DISPFB` change à **chaque vblank** (50 par seconde), et le jeu
ne dessine une nouvelle image que tous les 2 vblanks : il tourne à **25
images/s** en PAL (son propre compteur, `SHOW_PERF_INFO` dans `GAME.INI`,
affiche 25.00 FPS ; entre deux relevés, des milliers de blocs de code
s'exécutent exactement 108 fois pour 216 vblanks).

Une vraie image du jeu demande donc **2 fois** ce que l'étude comptait :

| par image du jeu, en ville (vue du toit) | compté jusqu'ici | réel |
|---|---|---|
| EE, travail réel | 1,2 M instructions | 2,4 M |
| VU1 | 1,7 à 2,0 M paires | 3,95 M |
| triangles | 31 K | 53 K |
| pixels GS (taille PS2) | 9 M | 18 M (affichage 7,1 M, ombres 11 M) |
| changements de cible | 52 | 111 |

Ce que ça change sur la Vita, tel quel :

- à 30 images/s : EE **110 à 140 %** d'un cœur (au lieu de 55 à 70 %), VU1
  **160 à 185 %** (au lieu de 79 à 93 %) ;
- à 25 images/s : EE 92 à 117 %, VU1 132 à 155 %.

Les mesures unitaires (coût par paire VU1, par instruction EE, par pixel,
par scène) restent justes ; seule la quantité par image change. Ce qu'on
peut retirer ou alléger pour tenir 30 images/s : section suivante.

Ordre des dessins d'une image (même vue) : 116 changements de cible, dont
98 sont de petites conversions de textures à palette (2 048 pixels chacune)
que le CPU pourrait faire. Il reste 17 scènes GXM au minimum en respectant
les relectures (scène principale, petite cible 128×128, tampon
d'ombres 256×256 et ses 4 passes qui se relisent elles-mêmes, application
sur l'image, réduction 128 → 16 pour l'image suivante), soit ~8,5 ms de GPU
par image au coût mesuré de 0,5 ms par scène.

## Ce qu'on peut couper pour viser 30 images/s (2026-11-27)

Le moteur lit dans `GAME.INI` des réglages de développement (détail et
tableau : `ps2/NOTES.md`, étape 11). Mesuré dans la même vue, par image :

| réglage | ce qui change à l'écran | EE | VU1 | pixels | scènes GPU |
|---|---|---|---|---|---|
| `DISABLE_STENCIL_SHADOWS` | plus d'ombres des immeubles sur la ville (l'ombre de Spider-Man reste) | −6 % | −6 % | **−60 %** | 17 → 10 |
| `FAR_CLIP_PLANE=300` | immeubles très lointains coupés, presque invisible | 0 % | −6 % | −3 % | = |
| `FAR_CLIP_PLANE=150` | lointain coupé, visible | −2 % | −10 % | −4 % | = |
| les deux premiers ensemble | | −6 % | −12 % | −62 % | 10 |
| `DISABLE_RENDER_ENTS` (test) | plus de Spider-Man ni de voitures | −13 % | −12 % | −1 % | 16 |
| `DISABLE_RENDER_RGNS` (test) | plus de ville | −34 % | −79 % | −34 % | = |

Sans effet ici : flous, particules, passes de détail, niveaux de détail
réduits. Le brouillard forcé rend l'image grise. Il reste 1,25 M
instructions EE par image même sans ville, sans voitures et sans ombres :
c'est la logique du jeu, qu'aucun réglage ne retire. La densité de la foule
et de la circulation se règle dans les scripts du jeu (`MAX_ONSCREEN`...),
pas encore mesurée ; dans cette vue, voitures et Spider-Man pèsent ~12 %.

Budget à 30 images/s (33,3 ms par cœur et par image) :

| | tel quel | ombres coupées + distance 300 | + travail technique |
|---|---|---|---|
| EE (1 cœur) | 35 à 45 ms | 33 à 42 ms | ~21 à 26 ms |
| VU1 | 59 ms | 52 ms | ~39 ms sur 2 cœurs |
| GPU | ~45 ms | ~23 à 28 ms | idem |

Le travail technique : mieux traduire le code EE (−25 à 40 %) et réécrire
à la main les 25 fonctions qui préparent l'affichage de la ville (77 % du
travail EE lié à la ville), passer deux programmes VU1 sur le GPU (déjà
faits, l'un est à alléger), répartir le reste du VU1 sur deux cœurs, et
faire écrire au VU1 des sommets prêts pour le GPU de la Vita.

**Conclusion.** Couper les ombres des immeubles est la décision qui compte
le plus : elle ramène le GPU sous les 33 ms. Côté CPU, les coupes visuelles
ne rapportent que 6 à 12 % ; c'est le travail technique qui fait la
différence : tel quel, il faudrait 120 à 140 % des trois cœurs (EE, VU1,
conversion des paquets GS, son et IOP) ; avec les coupes et ce travail,
70 à 80 %. Le cœur le plus chargé reste celui de l'EE (65 à 80 %), et le
gain espéré sur la traduction du code EE n'est pas encore mesuré : c'est le
point à vérifier en premier. 25 images/s (la cadence d'origine du jeu en
PAL) donne 20 % de marge en plus partout.
