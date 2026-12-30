# ED — éditeur de texte pour MS-DOS

ED est un éditeur de texte pour MS-DOS réel (16 bits), écrit en C pour
**Microsoft C 6.0**. Il sait ouvrir des fichiers de **plusieurs mégaoctets**
et coupe les lignes trop longues à l'affichage.

Depuis la version 5, il reprend **l'apparence et l'ergonomie d'EDIT**
(MS-DOS 6.22) : barre de menus, boîtes de dialogue, barre d'état, couleurs
gris sur bleu. Le moteur reste celui de la 4.18 : texte en blocs de 16 Ko
en mémoire EMS, annulation sur plusieurs niveaux, enregistrement vérifié.

![Menu Fichier](docs/ED5_menu_Fichier.png)

## Fonctions

- **Gros fichiers** : jusqu'à 8 Mo de texte avec l'EMS (environ 400 Ko sans).
  Aucune limite de longueur de ligne.
- **Coupure à l'affichage** : les lignes sont coupées après le dernier espace
  qui tient à l'écran. La coupure ne modifie jamais le fichier.
- **Menus façon EDIT** : Alt (appuyé puis relâché seul) ou F10 active la
  barre ; Alt+F, Alt+E, Alt+R ou Alt+A ouvre directement un menu. Les
  commandes indisponibles sont grisées.
- **Boîtes Ouvrir / Enregistrer sous** : liste des fichiers, des répertoires
  et des lecteurs, filtre (`*.TXT`), boîte d'erreur si un lecteur n'est pas
  prêt.
- **Chercher / Remplacer** : options « Différencier Majuscules/minuscules »
  et « Mot entier ». On peut remplacer après vérification de chaque
  occurrence ou tout remplacer d'un coup ; un seul Ctrl+Z annule toute
  la passe.
- **Annulation** : autant de niveaux que la mémoire le permet (Ctrl+Z,
  Ctrl+Y). Les frappes successives forment une seule modification.
- **Enregistrement sûr** : ED écrit d'abord `NOM.$$$`, le relit et le compare
  octet par octet au texte en mémoire, puis l'ancienne version devient
  `NOM.BAK`.
- **Sauvegarde automatique** dans `NOM.SAV`, proposée à la réouverture
  après une coupure.
- **Zoom** : 25, 28, 30, 34 ou 50 lignes à l'écran (carte VGA), avec
  Ctrl+- et Maj+Ctrl+- ou le menu Affichage. Le choix est retenu dans
  `ED.CFG`.
- **Économe** : pendant l'attente du clavier, le processeur est suspendu
  (HLT). Dans une VM, l'hôte ne consomme presque rien.

| Ouvrir | Remplacer |
|---|---|
| ![Ouvrir](docs/ED5_Ouvrir.png) | ![Remplacer](docs/ED5_Remplacer.png) |

## Utilisation

```
ED [fichier]
ED /?
```

F1 affiche la liste des raccourcis. Les principaux :

| Fichier | | Édition | | Recherche | |
|---|---|---|---|---|---|
| Nouveau | Ctrl+N | Annuler | Ctrl+Z | Chercher | Ctrl+F |
| Ouvrir | Ctrl+O | Refaire | Ctrl+Y | Suivant | Ctrl+G, F3 |
| Enregistrer | Ctrl+S | Couper | Ctrl+X | Remplacer | Ctrl+H |
| Enregistrer sous | Maj+Ctrl+S | Copier | Ctrl+C | | |
| Quitter | Ctrl+Q | Coller | Ctrl+V | | |
| | | Tout sélectionner | Ctrl+A | | |

Ctrl+- et Maj+Ctrl+- changent le nombre de lignes à l'écran (menu
Affichage). Ctrl+P affiche la version et la mémoire utilisée, Inser bascule entre
insertion et remplacement (INS / RFP en bas à droite). La liste complète
est dans [LISEZMOI.TXT](LISEZMOI.TXT).

## Configuration requise

- MS-DOS (testé sur MS-DOS 6.22, dans une VM UTM/QEMU), écran texte 80×25.
- Mémoire EMS (EMM386) recommandée pour les gros fichiers.

## Compilation

Microsoft C 6.0, modèle medium :

```
MAKE.BAT
```

`MAKE.BAT` lance `nmk` avec le `MAKEFILE` (édition de liens par `ED.LNK`).
Les `.OBJ` vont dans le répertoire `OBJ`, et seul ce qui a changé est
recompilé ; pour tout recompiler : `MAKE /a`. `PATH` doit contenir
`C600\BIN` et `C600\BINB`, et `INCLUDE` et `LIB` les répertoires de C600.

Jusqu'à la 5.1.0, ED se compilait avec Turbo C 2.0 (modèle small) ;
`MSC.C` et `MSC.H` refont avec Microsoft C les fonctions de Turbo C
qu'ED utilise.

## Banc d'essai du moteur

`MAKETEST.BAT` construit `TEST.EXE`, qui enchaîne des éditions aléatoires
comparées à une copie de référence, des enregistrements, des relectures et
des sauvegardes automatiques. Tous les 100 cycles, il charge, copie et
colle un gros fichier.

```
MAKETEST.BAT
TEST 2000 D:\ 0 1024
```

Paramètres : nombre de cycles, répertoire de travail, graine (0 = tirée de
l'heure), taille du gros fichier en Ko. Prévoyez environ trois fois cette
taille sur le disque, et nettement plus en EMS : 4 Mo libres ne suffisent
pas pour un fichier de 1 Mo, 8 Mo conviennent. La 5.0 a passé
`TEST 2000 E:\ 0 1024` sans erreur (8 Mo d'EMS, disque virtuel RAMDRIVE
de 4 Mo, 1 h 20 environ).

## Banc d'essai Linux

Le répertoire [`banc-linux/`](banc-linux/) compile **les vrais sources
d'ED** sous Linux avec gcc. Des bouchons simulent le BIOS, le DOS et les
fonctions de la bibliothèque C du DOS ; le clavier est piloté par un scénario de
touches et l'écran est enregistré en image PNG. Il sert à vérifier
l'affichage et le comportement sans passer par la VM. Les captures de
cette page viennent de là.

```
cd banc-linux
./build.sh
./edhost DISQUE scenarios/menus_et_boites.txt CAPTURES PIXEL.C
python3 snap.py CAPTURES/*.bin
```

`DISQUE` est un répertoire qui contient `C/`, `D/`... (le `C:\WORK` du DOS
correspond à `DISQUE/C/WORK`).

## Organisation des sources

| Fichier | Rôle |
|---|---|
| `ED.C` | Boucle principale, commandes, annulation, Chercher/Remplacer |
| `ED.H` | Déclarations communes, couleurs, codes de touches et de commandes |
| `BUF.C` | Texte en blocs de 16 Ko (EMS ou mémoire conventionnelle), réserves, journaux |
| `LAY.C` | Découpage du texte en rangées d'écran |
| `SCR.C` | Écriture directe en mémoire vidéo, seules les cellules modifiées |
| `KBD.C` | Clavier (BIOS), attente HLT, table des raccourcis |
| `MNU.C` | Barre de menus et menus déroulants |
| `DLG.C` | Boîtes de dialogue : messages, champs, cases, listes, boutons |
| `FDL.C` | Boîtes Ouvrir et Enregistrer sous |
| `FIO.C` | Chargement, enregistrement vérifié, sauvegarde automatique, `ED.CFG` |
| `MSC.C` | Fonctions de Turbo C refaites avec Microsoft C |
| `TEST.C` | Banc d'essai du moteur |

Les sources sont en CRLF et en page de codes 850, comme sous DOS.

## Limites

- Recherche sans distinction de casse pour les lettres ASCII seulement.
- Pas de souris, pas d'aide en ligne (F1 affiche la liste des raccourcis).
- L'historique d'annulation vit en mémoire : il n'est pas conservé à la
  fermeture.
- Un très long paragraphe (plusieurs Ko d'un seul tenant) ralentit un peu
  les déplacements verticaux.

## Versions

Voir [VERSION.TXT](VERSION.TXT). La branche `main` contient la version
courante ; la 4.18, d'avant l'interface façon EDIT, est gardée sous
l'étiquette `v4.18`.
