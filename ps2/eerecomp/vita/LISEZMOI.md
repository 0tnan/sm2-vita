# Banc d'essai EE sur la PS Vita

Ce programme exécute sur le processeur de la Vita le code de Spider-Man 2
traduit en C (`../ee2c.py`). Il le fait sur 131 moments enregistrés dans
Play! pendant le jeu en ville. Pour chacun, il vérifie qu'il obtient
exactement le même résultat que Play! et mesure le temps pris. Il ne lance
pas le jeu : c'est un test de vitesse et d'exactitude du processeur.

Fichiers :

- `eebench.vpk` : l'application (bulle « SM2 EE bench »), homebrew « sûr » ;
- `sm2ee.pak` : les 131 captures (57 Mo).

## Installation (VitaShell)

1. Sur la Vita, ouvrir VitaShell, puis Select → « USB connection » (câble
   USB) : la carte mémoire apparaît sur le Mac.
2. Copier `eebench.vpk` à la racine et `sm2ee.pak` dans un dossier
   `data/sm2ee/` (à créer), puis éjecter et quitter le mode USB.
   Autre voie, en FTP (Select → « FTP » dans VitaShell, qui affiche une
   adresse `ftp://IP:1337`) :

   ```sh
   curl -T eebench.vpk ftp://IP:1337/ux0:/
   curl --ftp-create-dirs -T sm2ee.pak ftp://IP:1337/ux0:/data/sm2ee/
   ```

3. Dans VitaShell, aller sur `ux0:/eebench.vpk`, Croix → installer.
4. Lancer la bulle « SM2 EE bench » depuis l'écran d'accueil.

Le test dure environ une minute. Les lignes vertes sont des captures
identiques à Play!, les rouges des différences. Une seule différence est
attendue (`cap_00494D6C_0`, qui lit des registres matériels). Le résumé
final donne :

- le nombre de captures identiques (attendu : 130/131) ;
- le nombre de cycles du processeur par instruction MIPS (le modèle A9
  prévoit 5,2 à 7,5) ;
- la part d'un cœur que prendrait l'EE en ville à 30 images/s.

Le détail est dans `ux0:data/sm2ee/result.txt`. START pour quitter.

## Reconstruire

`./build.sh` génère le sous-programme utile (2 472 fonctions), le compile
avec vitasdk et fait le `.vpk` (6 min la première fois). `./build.sh mac`
fait la même chose pour le Mac et lance le test : 130/131.
