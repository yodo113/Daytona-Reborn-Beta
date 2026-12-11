# Jeu en réseau : mesures, trame arcade, nouveau protocole (étude)

Étude du 10/12/2026, avant tout code. Banc : `tools/m2link` (deux bornes sans fenêtre ni son, un processus par borne,
délai réseau réglable). Circuit Beginner, 2 bornes, 130 s par essai. Données brutes : locales (`tmp-claude/lien`).

## 1. Ce qui se passe aujourd'hui (mesuré)

| | Images calculées par seconde | Entrée en course | Écart des adversaires entre les deux PC |
|---|---|---|---|
| Solo | 57,5 | – | – |
| Deux bornes, aucun délai | 26,6 / 27,8 | 0,00 s | jusqu'à ~45 unités |
| Deux bornes, 13 à 15 ms par trajet (relais) | 18,6 / 22,4 | 1,90 s | jusqu'à 136 unités (médiane), 174 (max) |

Une voiture à 300 km/h fait environ 1,3 unité par image. Les images calculées se lisent au compteur du jeu (0x5010b0).

- **Lenteur.** À chaque image le programme attend que l'indicateur de la carte de liaison (bit 7 de 0x1a14002) change :
  des données neuves (boucle à 0x1b248). Une image par aller-retour. Sans délai réseau, la réponse attend déjà
  l'image suivante de l'autre borne : la moitié de la vitesse, même sur le réseau local.
- **Voitures à l'arrêt.** Les adversaires roulent sur chaque PC, pas seulement chez l'hôte. L'hôte envoie leur rang sur la
  trajectoire ; l'invité règle leur vitesse sur l'écart (0x11310 à 0x113c0). Comme les deux PC ne calculent pas à la même
  vitesse et n'entrent pas en course ensemble, les adversaires de l'invité prennent de l'avance, puis freinent pour
  attendre ceux de l'hôte. À 30 s de course avec le délai du relais : 10 adversaires sur 14 presque arrêtés
  chez l'invité, 0 chez l'hôte.
- **Voiture distante.** Elle est recopiée de la dernière trame, puis avancée d'une image (0x1a9e8, 0x1ab94). Trame reçue :
  âge médian 65 à 77 ms, 5 % au-delà de 140 ms, maximum 270 ms. Le calcul étant ralenti, le décalage reste petit (au plus 4,9 unités).
  Un saut de 50 à 63 unités a lieu au moment où l'autre PC entre en course (entrées décalées de 1,9 à 2,3 s).
  **La disparition en pleine course vue par Mel n'a pas été reproduite au banc** : le dessin n'y est pas mesuré.

## 2. La trame arcade

Carte de liaison à 0x1a10000. Chaque borne écrit son bloc à 0x1a12000 ; les blocs reçus arrivent à 0x1a121c0, un bloc de
0x1c0 (448) octets par borne, 8 blocs (0xe00 octets par envoi, plus un octet de type). Nombre de bornes : 0x540001, notre numéro : 0x540002.
Le bloc de la borne `id` est à la case `(n - 1 - moi + id) mod n`. Une donnée traverse l'anneau borne par borne :
le jeu accepte donc déjà des données vieilles de plusieurs images.

| Octets du bloc | Contenu | Écrit par |
|---|---|---|
| 0x00-0x07 | classement des bornes | hôte |
| 0x08 | compte à rebours des menus | chacun |
| 0x0a | compteur d'images (octet bas) : l'horloge commune 0x540058 | hôte |
| 0x0b-0x0e… | nombre et liste des bornes en course | hôte |
| 0x15, 0x1f | options (bit 7 : reçu) | chacun |
| 0x16, 0x1d | 0x5010a4 (sens exact à préciser) | chacun |
| 0x17 | circuit | hôte |
| 0x18, 0x19 | borne menante, inscription | chacun |
| 0x1b, 0x1c | mode et étape du jeu (18 : choix, 22 : course) | chacun |
| 0x1e | contre-la-montre | chacun |
| 0x20-0x27, 0x2e | un réglage par borne (0x5fe604) | hôte / chacun |
| 0x28 | chronomètre 0x5010d0 | hôte |
| 0x2c, 0x2f, 0x30 | meilleur avancement, bornes présentes, tour maximal | hôte |
| 0x3c | somme des 15 mots précédents (bloc refusé si fausse ; juste sur 4 674 trames sur 4 674) | chacun |
| 0x40-0xe7 | les 168 premiers octets de la voiture locale | chacun |
| 0x120- | adversaires : 4 octets chacun (indicateurs, rang sur la trajectoire) | chacun, lu chez l'hôte |

Voiture (même décalages dans le bloc + 0x40 et en mémoire ; voiture locale à 0x505180, les autres tous les 0x300) :
+0x1c/20/24 position (flottants), +0x28/2a/2c et +0x4c/4e/50 angles, +0x34 vitesse, +0x48 cap du déplacement,
+0x30, +0x5a, +0x74 à +0x88, +0x9e à +0xa4 : roues, châssis, effets (repris tels quels), +0x60 avancement, +0x71 tour.
La hauteur est recalculée sur la route par celui qui reçoit.

## 3. Nouveau protocole (écrit le 10/12, protocole 2 de HubLink)

Code : `src/runtime/net_cabinet.*` (états, horloge, blocs), `net_opponents.h` (adversaires), `comm_board.cpp` (`set_cabinet`),
`src/app/hub_link.*` (messages, circuit et durée, retour au salon), `main.cpp` (écrans). Programme arcade inchangé.

1. Chaque PC envoie son bloc (448 octets) avec son numéro de tic, un tic sur deux, ou aussitôt qu'un choix ou un événement change.
   L'hôte ajoute ses adversaires (34 octets chacun). Personne n'attend jamais.
2. À chaque image, `NetCabinet` donne à la carte de liaison les blocs des autres : dernier état avancé jusqu'au tic présent
   (vitesse et virage des trois derniers états), correction fondue, événements montrés un par un, somme refaite.
   Au-delà d'un quart de seconde sans nouvelles la voiture ralentit puis s'arrête ; après 10 s, le joueur est parti.
3. Chaque PC qui atteint la course attend sur la ligne ; quand tous y sont, l'hôte donne l'instant du tic 0 sur son horloge. Chacun suit
   ensuite cette horloge (un tic de plus ou de moins quand il le faut).
4. Adversaires : ceux de l'hôte font foi. Le programme de l'invité ne peut pas s'en passer (il les dessine et calcule les chocs à partir de
   ses propres données), donc ses copies restent en mémoire, mais elles sont recalées en continu sur l'hôte : l'état reçu pour le tic t est
   comparé à la copie telle qu'elle était au tic t. On n'écrit que des données, entre deux images.
5. Start, circuit et boîte sont pressés pour le joueur ; notre écran couvre ceux de la borne jusqu'au départ, puis après les résultats.
   Quand tous ont fini, l'hôte ramène tout le monde au salon.

6. Un joueur qui part n'arrête plus les autres : sa voiture ralentit, s'arrête, puis est sortie de la piste après une seconde (60 tics). Si c'est
   l'hôte, chaque invité finit sa course seul, puis la partie se termine. Un joueur muet 10 s compte comme parti. Avant le départ, la
   course n'est abandonnée que si l'hôte part, s'il ne reste personne, ou si le partant n'avait pas encore parlé.
   Banc : départ de l'invité et départ de l'hôte, pleine vitesse ensuite ; course entière après le départ de l'invité, OK jusqu'aux résultats.

L'ancien échange reste disponible chez l'hôte avec `M2_NET_RING=1` (câble ou réseau local ; écrans arcade visibles, vitesse réduite).

## 4. Mesures au banc (autopilote, 100 s, 2 bornes sauf indication, délai par trajet + 0 à 8 ms de gigue)

| Délai | Images/s hôte / invité | Autre voiture, écart médian / 99 % | Adversaires, écart médian | Arrêtés |
|---|---|---|---|---|
| 0 ms | 57,5 / 57,5 | 0,1 à 0,2 / 0,9 | 0,1 | 0 |
| 50 ms | 57,5 / 57,5 | 0,1 à 0,3 / 0,6 | 0,2 | 0 |
| 100 ms | 57,5 / 57,5 | 0,1 à 0,2 / 2,0 | 0,2 à 0,3 | 0 |
| 30 ms, 3 bornes | 57,4 | 0,1 à 0,2 / 2,1 | non mesuré | – |

Une voiture mesure environ 4 à 5 unités et fait 1,3 unité par image à 300 km/h. Course entière (jusqu'au retour à l'accueil de la borne) : OK à 30 ms.

## 5. Reste à vérifier ou à savoir

- **Essai en jeu** : fait le 10/12 au pilote automatique, deux fenêtres d'un même PC, par le relais (`M2_NET_TEST`, voir `src/app/net_test.h`).
  Salon, course entière, résultats et retour au salon : bons. Départ de l'invité : 14 adversaires arrêtés, puis 0 après correction (un essai de chaque,
  défaut non reproduit au banc). Départ de l'hôte : l'invité continue. Reste : le son, deux PC, deux joueurs humains, et des chutes d'affichage non expliquées.
- **Chocs entre joueurs** : chacun calcule le sien contre la position estimée de l'autre. Au moment d'un coup de frein ou d'un choc l'écart
  monte (jusqu'à 7 unités un court instant à 100 ms).
- **Disparition** d'une voiture : cause probable trouvée au banc, pas encore confirmée en jeu. Avec l'ancien échange, le niveau de détail
  (+0xd0) de groupes de voitures placées devant le joueur tombe à 0 (pas dessinées) pendant 1 à 5 images : 427 relevés sur 4310 dans un
  essai de 150 s. Avec le nouveau : 0 sur 943. Ces relevés concernent des adversaires ; la voiture de l'autre joueur elle-même n'a pas été
  prise sur le fait.
- **Adversaires roses** : c'est la borne. Le programme peint tous les adversaires en rose quand des bornes sont reliées (vu avec l'ancien échange et
  le nouveau, images `--pictures` de m2link, planche locale `essais/protocole-20261210/voitures-roses.png`). Pas un défaut de la liaison.
- **4 et 8 joueurs** (30 ms, 100 s, le dernier quitte à 60 s) : pleine vitesse partout, autres voitures à 0,14-0,16 près (99 % : 0,7), aucun
  adversaire arrêté. Au banc sur un seul PC ; pas essayé par le relais, dont le quota gratuit reste à vérifier à ce nombre.
- Quota gratuit du relais : environ 30 messages par seconde et par sens au lieu de 60.
