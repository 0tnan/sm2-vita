# Spider-Man 2 sur PS Vita, version 1.1

## Installer

1. Copier `sm2vita.vpk` sur la console et l'installer avec VitaShell.
   Accepter l'avertissement sur les droits étendus.
2. HENkaku Settings → activer les homebrews non sécurisés (« unsafe homebrew »).
   C'est nécessaire pour exécuter du code généré.
3. Vérifier que `ur0:data/libshacccg.suprx` existe. Sinon, le homebrew
   ShaRKF00D l'installe.
4. Copier l'ISO PS2 **européen** du jeu (SLES-52372, 4,13 Go, celui de
   `sm2-vita/iso/` dont le nom commence par « Spider-Man 2 (Europe) ») dans
   `ux0:data/sm2vita/`. Le nom est libre, l'extension doit être `.iso`, et il
   ne faut qu'un seul jeu européen dans ce dossier. L'ISO ne ralentit pas le jeu : le
   jeu y lit ses fichiers comme il le ferait dans un dossier. `log.txt`
   donne le temps réellement passé à attendre la carte (`[STAT] disc`).
5. Pour la vitesse : avoir le plugin **CapUnlocker** actif (`ur0:tai/`). Il
   ouvre aux programmes le quatrième cœur du processeur, normalement réservé
   au système. Sans lui le jeu fonctionne aussi, sur trois cœurs, plus
   lentement dans la ville. La ligne `[HOST] fourth core` de `log.txt` dit ce
   qu'il en est.
6. Lancer « Spider-Man 2 » (la bulle s'appelait « Portage PS2 » jusqu'à la 0.54).

Les shaders sont déjà compilés dans le VPK. S'il en manque un, la console le
compile (l'image se fige un instant) puis le garde.

## Commandes

| PS2 | PS Vita |
|---|---|
| L2 / R2 | L / R |
| L1 / R1 | coins hauts de l'écran tactile |
| L3 / R3 | coins bas de l'écran tactile |
| le reste | identique |

Dans le menu pause, L et R changent aussi d'onglet (depuis la 0.53) : pas besoin
de toucher l'écran.

**Sauvegarder** : Start, puis R jusqu'à l'onglet « SAUV./CHARG. ». Les sauvegardes sont dans
`ux0:data/sm2vita/vfs/mc0/`. Jusqu'à la 0.22 le jeu les enregistrait mais ne les
retrouvait pas ; elles n'étaient pas perdues, la 0.23 les relit. Au démarrage,
« CHARGEMENT RÉUSSI » apparaît avant les logos quand une sauvegarde est trouvée.

## Langues (depuis la 1.1)

Les textes et les voix se choisissent séparément, dans la page RÉGLAGES (voir
plus bas). Le choix s'applique **au prochain lancement du jeu**. Sans y
toucher, le jeu reste en français.

| | Choix |
|---|---|
| Textes | français, anglais, allemand, espagnol, italien |
| Voix | français, allemand, espagnol, et anglais avec le disque américain |

**Voix anglaises** : elles ne sont pas sur le disque européen. Il faut l'ISO PS2
**américain** de son propre jeu (SLUS-20776), en plus de l'européen. Une des deux façons :

- copier `voix-anglaises.bin` (614 Mo) dans `ux0:data/sm2vita/`. Ce fichier se
  fait sur l'ordinateur : `./fabrique.sh <jeu européen.iso> <jeu américain.iso>` ;
- ou copier l'ISO américain entier (4,13 Go) dans `ux0:data/sm2vita/us/`.

« ANGLAIS » apparaît alors dans la ligne des voix. Si le fichier manque ou est
incomplet, le jeu démarre quand même, avec les voix du disque européen, et
`log.txt` dit pourquoi (`English voices`).

Les sauvegardes sont les mêmes dans toutes les langues.

## Page RÉGLAGES (depuis la 0.53, appelée GRAPHISMES jusqu'à la 1.0)

Start, onglet OPTIONS (avec L ou R), puis **SELECT**. Haut et bas choisissent une
ligne, gauche et droite la changent, triangle revient au menu du jeu. Tout
s'applique sans relancer le jeu, sauf les langues.

| Ligne | Choix |
|---|---|
| Qualité | règle d'un coup les quatre lignes suivantes : complète, équilibrée, fluide |
| Densité de la foule | nombre de piétons : complète, moyenne (50 %), faible (25 %) |
| Circulation | nombre de voitures : complète, moyenne (50 %), faible (25 %) |
| Niveau de détail | distance où le décor de la rue disparaît : complet, moyen (75 %), bas (50 %). Les gens, les ennemis et les voitures se voient toujours d'aussi loin que dans le jeu d'origine |
| Distance d'affichage | jusqu'où les immeubles sont dessinés : complète, moyenne (600 m), courte (300 m) |
| Ombres des immeubles | non (défaut) ou oui, comme sur PS2. Depuis la 0.55 elles sont calculées par la puce graphique : justes, et bien plus légères (jusqu'à la 0.54 elles assombrissaient toute l'image et coûtaient cinq fois plus) |
| Anticrénelage | non, ×2, ×4 (défaut) |
| Rythme des images | variable (défaut), ou fixe à 20 images par seconde au plus |
| Lieux sur la mini-carte | non (défaut, comme le jeu d'origine) ou oui : la mini-carte montre aussi les lieux de la grande carte (boutiques, pizzeria, appartement de MJ, Daily Bugle ; celui de Peter et le théâtre quand le jeu les a révélés). À moins de 100 m environ, l'icône est à sa place ; jusqu'à 500 m, elle est au bord et donne la direction (pour les boutiques, seulement la plus proche) |
| Langue des textes, langue des voix | depuis la 1.1, voir « Langues ». Au prochain lancement |

Sans y toucher, la ville est celle du jeu d'origine. La foule, la circulation,
le détail et la distance ne changent rien dans les lieux fermés (intérieurs,
théâtre, arène et autres niveaux de boss), qui restent toujours complets. Les voitures et les
piétons déjà là ne disparaissent pas d'un coup : leur nombre baisse en se
déplaçant. Les choix sont gardés dans `ux0:data/sm2vita/graphismes.txt`, qui
passe avant `options.txt` ; effacer ce fichier revient à `options.txt`.

## Réglages : `ux0:data/sm2vita/options.txt`

Le fichier est créé au premier lancement.

| Ligne | Effet |
|---|---|
| `ombres=0` | ombres des immeubles coupées (défaut, un peu plus rapide) ; 1 : actives, comme dans la page RÉGLAGES |
| `distance=0` | distance d'affichage du jeu ; essayer 300 ou 150 pour alléger |
| `vitesse=100` | vitesse du jeu, en % de celle de la PS2 (depuis la 0.30). 100 : la vraie vitesse de la PS2. 85 : un peu plus lent, de façon régulière. La 0.30 et la 0.31 écrivent 85 si la ligne manque, les suivantes 100. Tout suit : personnages, voitures, son, vidéos, chronos. De 25 à 100 |
| `stick=0` | à ajouter pour retrouver la direction de la PS2 : le héros va tout droit ou à plus de 22° de côté, rien entre les deux. Par défaut (depuis la 0.31), il suit exactement l'angle du stick gauche, et marche dès 20 % d'inclinaison au lieu de 40 % |
| `limite=1` | vitesse plafonnée à celle de la PS2 (ou à `vitesse`). 0 : aucun plafond, `vitesse` ne sert plus |
| `horloge=8` | défaut, le meilleur réglage mesuré : le jeu saute des images au lieu de tourner au ralenti. 1 : aucune image sautée, mais ralenti fort. 14 : encore moins de ralenti, mais les vidéos prennent du retard |
| `coeurs=4` | utilise aussi le quatrième cœur (plugin CapUnlocker). 3 : ne pas l'utiliser, à essayer si l'image a un défaut (surtout depuis la 0.30, sur les personnages) ou si la console devient instable |
| `vif1_fil=3` | à ajouter avec 0 si l'image a un défaut ou si le jeu se bloque : la géométrie revient sur le premier cœur (plus lent) |
| `immeubles=1` | depuis la 0.34 (plus de modèles dans la 0.35, le sol de la ville dans la 0.36, la plus grande partie du décor fixe dans la 0.37) : une partie des immeubles, du décor et le sol sont calculés par la puce graphique, et leurs modèles restent prêts en mémoire. À ajouter avec 0 si des immeubles ou le sol sont faux (déformés, mal éclairés, absents, qui clignotent) ; 2 : calculés par la puce graphique, mais sans garder les modèles |
| `mesure=0` | pour les essais : 1 = la ville disparaît 5 secondes toutes les 30, exprès, pour savoir ce qu'elle coûte (c'était le réglage de la 0.43). 0 : elle reste toujours affichée |
| `boites=1` | depuis la 0.40 (fausses dans celle-ci, réparées dans la 0.41) : les façades lointaines et une partie du mobilier urbain (de simples boîtes) sont dessinées par la puce graphique. À ajouter avec 0 si certaines sont fausses ou manquent |
| `facades=1` | depuis la 0.45 : les morceaux d'une même façade sont envoyés ensemble au dessin. À ajouter avec 0 si des façades d'immeubles sont fausses ou manquent, ou si les ombres des immeubles (0.55) sont fausses |
| `comparer=0` | pour les essais : à ajouter avec 1 pour que, toutes les 30 secondes, le jeu passe 5 secondes sans `immeubles` et que `log.txt` mesure le gain au même endroit. Coupé par défaut depuis la 0.38 (il coûtait environ 3 % de vitesse en moyenne) |
| `iop_fil=3` | défaut depuis la 0.45 : la puce son/disque de la PS2 tourne toute seule sur le cœur du dessin. Si le son, les vidéos ou les chargements se comportent mal, ajouter `iop_fil=1` (le jeu l'attend plus souvent), et si ça ne suffit pas `iop_fil=0` (elle revient sur le premier cœur, plus lent) |
| `video_fils=2` | défaut depuis la 0.54 : pendant les vidéos (logos, films), deux cœurs qui n'avaient rien à faire aident à décoder l'image. À ajouter avec 0 (un seul cœur), puis -1 (comme avant la 0.54, vidéos au ralenti), si une vidéo a un défaut |
| `reserve=1` | défaut depuis la 0.45 : le jeu prépare l'image suivante sans attendre que la précédente soit finie. À ajouter avec 0 si le jeu ou l'image se comporte bizarrement (plus lent) |
| `passants=1` | depuis la 0.47 : les passants sont calculés par la puce graphique. À ajouter avec 0 s'ils sont déformés, mal éclairés ou absents |
| `murs=1` | depuis la 0.47 : les façades de près sont calculées par la puce graphique. À ajouter avec 0 si des murs ou des vitres sont faux ou manquent |
| `coupe=1` | depuis la 0.46 : la géométrie est partagée entre deux cœurs d'après la nouvelle image, et peut l'être entre deux passants. À ajouter avec 0 pour revenir au partage de la 0.45, si l'image a un défaut nouveau (surtout sur les passants) |
| `reprises=0` | pour les essais : les deux moitiés de la géométrie s'échangent du travail. Mesuré sans gain, à laisser à 0 |
| `son_etire=1` | le son est étiré à la vitesse réelle du jeu, sans changer de hauteur. 0 : comme avant la 0.22, avec des coupures quand le jeu ralentit |
| `son_fil=2` | défaut depuis la 0.45 : le son est mixé avec la puce son. À ajouter avec 1 (comme avant la 0.45) ou 0 si le son a un défaut |
| `bandes=1` | à ajouter avec 0 si l'image a un défaut apparu avec la 0.24 ou la 0.25 (triangles qui partent dans tous les sens, morceaux manquants) : les sommets sont de nouveau recopiés par le processeur (plus lent) |
| `quartiers=0` | à ajouter si la ville se charge mal depuis la 0.26 : le jeu reprend son temps de chargement d'origine, 2 ms par image (les quartiers arrivent plus tard) |
| `avance=1` | à ajouter si l'image ou le son saccadent depuis la 0.27 : retour au rythme de la 0.26. 0 : à celui d'avant, où une image prête attend la fin de la synchro d'écran (un peu moins d'images/s) |
| `bonus=7` | défaut depuis la 0.47 : quand il est en avance, le jeu peut recevoir autant de temps de calcul que sur la vraie PS2, au lieu d'être endormi au milieu de son travail (nettement plus d'images/s). À ajouter avec 1 pour le rythme des versions 0.27 à 0.46 si les personnages, la caméra ou une mission se comportent bizarrement ; 0 : aucun temps en plus |
| `pas=1` | défaut depuis la 0.48 : le jeu avance par pas réguliers, accordés à l'écran de la Vita, et chaque image reste affichée exactement le temps pour lequel elle a été calculée. **À ajouter avec 3 pour un rythme fixe** : 20 images par seconde au plus, toutes de la même durée (moins d'images dans les scènes vides, mais presque aucune variation). 0 : comme avant la 0.48 |
| `vif2_prio=40` | défaut depuis la 0.48 : la géométrie passe avant les tâches du système sur le quatrième cœur. À ajouter avec A0 (comme avant) si la console réagit mal pendant le jeu (touche PS, notifications) |
| `listes_tri=1`, `memoire=1` | depuis la 0.49 : le fil du dessin garde d'une image à l'autre les listes de triangles et les réglages de la puce graphique au lieu de les refaire. À ajouter avec 0, l'un puis l'autre, si des triangles manquent ou si des objets ont la mauvaise transparence depuis cette version |
| `textures=0` | à ajouter si une texture ou une couleur est fausse depuis la 0.28 : les textures et les palettes sont de nouveau refaites à chaque image (plus lent) |
| `reveils=1` | à ajouter si le jeu se fige depuis la 0.28 : les threads endormis se réveillent de nouveau tout seuls 2000 fois par seconde (plus lent) |
| `iop=0` | à ajouter si le son, les vidéos ou les chargements se comportent mal depuis la 0.29 : le second processeur de la PS2 est de nouveau traduit pendant le jeu (plus lent) |
| `lecture=1` | depuis la 0.50 : la carte mémoire est lue dès que le jeu demande quelque chose, sans l'arrêter pendant ce temps (moins d'à-coups en ville). À ajouter avec 2 (comme avant la 0.50) si un chargement se comporte mal, puis avec 0 (aucune lecture d'avance) si ça ne suffit pas |
| `foule=100`, `circulation=100`, `detail=100` | depuis la 0.53 : comme dans la page RÉGLAGES, en %, avec toutes les valeurs possibles (`detail` de 20 à 200) |
| `scenes=1` | depuis la 0.53 : une cinématique dont le son arrive en retard ne reste plus cachée derrière « CHARGEMENT EN COURS ». 0 : comme le jeu d'origine |
| `fumee=1` | depuis la 0.57 : la fumée, le feu et les halos ont leur propre programme sur la puce graphique, bien plus léger. À ajouter avec 0 s'ils sont absents ou d'une mauvaise couleur |
| `lieux=0` | depuis la 0.58 : 1 montre les lieux de la grande carte sur la mini-carte, comme dans la page RÉGLAGES |
| `textes=2`, `voix=2` | depuis la 1.1 : langue des textes et des voix, comme dans la page RÉGLAGES. 0 anglais, 2 français, 3 allemand, 4 espagnol, 5 italien (textes seulement) |
| `toiles=12` | depuis la 0.59 : les longues toiles ne cherchent les murs que juste autour d'elles, ce qui évite de grosses chutes quand on se balance très vite. Le nombre est la taille, en mètres, à partir de laquelle ça s'applique. 0 : comme le jeu d'origine |
| `mouvements=1` | depuis la 1.0 : les animations des personnages déjà décompressées restent en mémoire, ce qui évite de grosses chutes quand beaucoup de personnages différents sont proches. À ajouter avec 0 si un personnage bouge de façon bizarre |
| `lissage=2` | depuis la 0.52 : les bords des objets sont lissés (anticrénelage ×4) par la puce graphique, sans ralentir le jeu. 1 : ×2, plus léger. 0 : aucun, l'image des versions d'avant. À essayer si l'image a un défaut nouveau sur les bords |
| `vu1_natif=1`, `ee_natif=1` | à ajouter avec 0 pour chercher un défaut (beaucoup plus lent) |

## Police

Les textes de la page RÉGLAGES utilisent la police Michroma (© 2011 The Michroma Project Authors), sous licence SIL Open Font License 1.1.

## En cas de problème

Récupérer dans `ux0:data/sm2vita/` : `log.txt`, `log-precedent.txt`,
`stderr.txt`, et le fichier `psp2core-…` le plus récent de `ux0:data/` si la
console a affiché une erreur. `log.txt` donne toutes les 5 secondes la
vitesse réelle (50 vblank/s = vitesse de la PS2, 42,5 avec `vitesse=85`), et sur sa première ligne la
version du portage.

Récupérer aussi les fichiers `vu1-….bin` du même dossier s'il y en a : le jeu a
utilisé un programme graphique que le portage ne connaît pas encore. Il
fonctionne, plus lentement, et ces fichiers servent à écrire sa version rapide.
Ceux créés avant la 0.23 ne servent plus (elle a leur version rapide) : ils peuvent
être effacés, ou laissés.

**La 0.53, la 0.54 et sans doute des versions d'avant pouvaient tomber à 3 ou 4 images par seconde** pendant une à deux minutes, après plusieurs minutes de trajet en ville, quand
certains décors étaient à l'écran. Corrigé dans la 0.55 ; dans les versions d'avant, relancer le jeu ou ajouter `boites=0` l'évite.

**De la 0.53 à la 0.55, passer du rythme fixe au rythme variable pouvait bloquer le jeu à 16,7 images par seconde** jusqu'à ce qu'on le relance. Corrigé
dans la 0.56 ; dans les versions d'avant, choisir « variable » puis quitter et relancer le jeu.

**Jusqu'à la 0.56, certains lieux fermés ramaient** : théâtre en feu de Mysterio, entrée et gros plans de Quentin Beck, quelques intérieurs, départ vers la statue
de la Liberté. Depuis la 0.57, leur décor est calculé par la puce graphique, et la fumée lui coûte plusieurs fois moins.

**La 0.45 pouvait planter** au bout d'un moment, au hasard, quand le jeu retirait de la mémoire une texture
encore en cours de dessin. Corrigé dans la 0.46 ; `reserve=0` évite aussi le défaut sur la 0.45.

## Mise à jour depuis une version précédente

Installer le nouveau VPK par-dessus l'ancien. L'ISO et `options.txt` restent
en place. Un `options.txt` d'avant la 0.19 est réécrit une seule fois au premier
lancement : `horloge` passe à 8 et la ligne `coeurs=4` est
ajoutée ; les autres réglages ne changent pas. La 0.22 y ajoute la ligne
`son_etire=1`, la 0.30 la ligne `vitesse`.
