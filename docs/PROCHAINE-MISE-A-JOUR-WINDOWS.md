# Daytona Reborn 0.18.3 bêta pour Windows

[English](#english)

## Nouveautés de la 0.18.3

- Ajoutez les cinq circuits de jour en solo après l’installation depuis **Réglages → Jeu → Circuits Dreamcast**. Le sélecteur de disque reste indépendant de celui de la ROM arcade. [Étapes et formats](INSTALLATION-FR.md#ajouter-les-circuits-après-installation)
- Sur Dinosaur Canyon, le reflet de la lunette arrière suit désormais la vitre dans l’ombre comme en plein jour. Cela corrige le saut des renforts à la transition dans le tunnel avec le lissage.
- Si NVIDIA App reconnaît le jeu, **Réglages → Améliorations** permet de demander l’activation d’**Éclat dynamique RTX** pour Daytona. Les deux curseurs restent dans le filtre NVIDIA, accessible avec **Alt + F3**.

## Nouveautés de la 0.18.1

- Le lanceur bleu rassemble le choix de la course, la langue et la recherche de mises à jour. Le lecteur permet de répéter une partie du morceau. F4 affiche les images par seconde.
- Beginner de nuit a sa propre lune. Les reflets de la lunette arrière sont facultatifs sous Direct3D 12. Ils sont désactivés au départ et le choix prend effet après relance. Le décor lointain ou hors champ et les rivaux peuvent manquer dans le reflet.
- Le programme demande votre archive arcade Révision A de 1994 et accepte une image personnelle Dreamcast USA MK-51037 V1.004 pour les cinq circuits facultatifs. ZIP, CHD, 7z et CUE avec ses pistes sont proposés.
- Chaque bouton d’affectation des vitesses a un identifiant distinct. Le contrôle des circuits supplémentaires ne dépend plus du programme CTest.

## Historique de la 0.18

**L’installation est environ trois fois plus rapide** : 3 min 49 au lieu de 11 min 23, ou 5 min 37 avec les cinq circuits Dreamcast. Ces temps sont mesurés sur un PC rapide, avec les outils déjà installés. Comptez bien plus sur un PC lent ou neuf.

### Jeu en ligne

- Les voitures de l’ordinateur roulent à leur allure normale et se dépassent de nouveau. Avant, elles ralentissaient dès qu’on jouait à deux.
- Elles ont des couleurs différentes.
- Les chocs donnés par le joueur invité comptent aussi chez l’hôte.
- La voiture adverse ne saute plus à l’arrivée.
- Nouveau bouton « Inviter sur WhatsApp ». Le message, le lien et la version à avoir sont déjà écrits.
- Tous les joueurs doivent avoir la même version. Une 0.17 ne peut pas rejoindre une 0.18.

### Collisions

- Une voiture poussée contre un mur s’y enfonce beaucoup moins souvent sur Beginner et Dinosaur Canyon : elle glisse le long du mur. Il reste des essais à faire sur Expert.
- Quand vous plaquez une voiture de l’ordinateur contre un mur, c’est elle qui peut se retourner, pas la vôtre. Cela reste à confirmer en ligne.

### Menus

- Les textes sont plus gros, surtout dans le choix des courses.
- À l’accueil, « Jouer » et « Multijoueur » sont côte à côte.
- « Jouer » répond de nouveau après une course, au clavier et à la manette.
- Le menu en arabe est corrigé et des textes manquants sont ajoutés dans d’autres langues.

### Image et circuits

- De nuit, sur Expert et Dinosaur Canyon : une nouvelle Lune, plus grosse, avec des cratères. Elle éclaire les nuages.
- De nuit : les halos les plus vifs sont adoucis.
- Expert : les quatre arches du pont et la base de la tour s’affichent. Les adversaires et la minicarte restent visibles en 21:9, 32:9 et 48:9.
- Dinosaur Canyon : les textures du départ direct sont corrigées et le ciel est centré en 21:9.
- Circuits Dreamcast : le damier et les bandes jaunes sont dessinés au départ, et la caméra d’introduction ne se relance plus pendant la course.
- Les chronos restent à leur place à partir du 5e tour.

### Son

- Les coupures de son à 44,1 kHz sont supprimées et la liste des musiques est corrigée.
- Les annonces de course ont leur propre réglage. Celle du dernier tour arrive au bon moment sur les circuits Dreamcast.

### Jeu à deux ou trois sur le même PC

- Les départs sont synchronisés et le chrono n’avance plus en double.
- Une manette débranchée peut être rebranchée pendant la course.

### Installation et mise à jour

- La fenêtre montre les étapes, une barre de progression et le temps passé. Un bouton permet d’arrêter, puis l’installation reprend avec la même ROM.
- Les dossiers avec des accents ou des espaces sont acceptés.
- **Update** accepte les versions 0.15 à 0.18.1. Il garde votre ROM, vos réglages, vos sauvegardes, vos musiques ajoutées et votre disque Dreamcast s’il est toujours au même endroit.

[Guide d’installation](INSTALLATION-FR.md)

## English

### Changes in 0.18.3

- Add the five daytime solo tracks after setup under **Settings → Game → Dreamcast tracks**. The disc picker and arcade ROM picker are independent. [Steps and formats](INSTALLATION-EN.md#add-tracks-after-setup)
- On Dinosaur Canyon, the reflection now follows the rear glass in shade as well as sunlight. This fixes a jump in the window braces when entering shadows with motion smoothing enabled.
- When NVIDIA App recognizes the game, use **Settings → Enhancements** to request **RTX Dynamic Vibrance** for Daytona. Adjust intensity and saturation in the NVIDIA filter with **Alt + F3**.

### Changes in 0.18.1

- The blue launcher offers track and language selection, an update button, music loop points and an F4 frame rate counter.
- Beginner has its own moon at night. Optional rear window reflections are off by default. Enable them under Enhancements on Direct3D 12 and restart. Distant scenery, off-screen objects and nearby cars may be missing from the reflection.
- Setup identifies the 1994 arcade Revision A set and accepts your optional US Dreamcast MK-51037 V1.004 image in ZIP, CHD, 7z or CUE with its tracks.
- Gear bindings have distinct button IDs. The extra course check can run without CTest on the path.

### Previous release (0.18)

**Setup is about three times faster**: 3 min 49 s instead of 11 min 23 s, or 5 min 37 s with the five Dreamcast tracks. These times were measured on a fast PC with the tools already installed. Allow much longer on a slow or new PC.

### Online play

- Computer cars drive at their normal pace and overtake each other again. They used to slow down as soon as two people played.
- They have different colours.
- Hits made by the guest player also count on the host’s side.
- The other player’s car no longer jumps at the finish.
- New “Invite on WhatsApp” button. The message, the link and the version needed are already written.
- Every player needs the same version. 0.17 cannot join 0.18.

### Collisions

- A car pushed against a wall sinks into it much less often on Beginner and Dinosaur Canyon: it slides along the wall. Expert still needs more testing.
- When you pin a computer car against a wall, that car can roll over instead of yours. This is still to be confirmed online.

### Menus

- Text is larger, especially when choosing a race.
- “Play” and “Multiplayer” are side by side on the home screen.
- “Play” responds again after a race, with keyboard and controller.
- The Arabic menu is fixed, and missing text was added in other languages.

### Picture and tracks

- At night, on Expert and Dinosaur Canyon: a new, larger Moon with craters. It lights the clouds.
- At night: the brightest halos are softer.
- Expert: all four bridge arches and the base of the tower are drawn. Opponents and the minimap stay visible in 21:9, 32:9 and 48:9.
- Dinosaur Canyon: textures are fixed when starting directly, and the sky is centred in 21:9.
- Dreamcast tracks: the chequered line and yellow stripes are drawn at the start, and the intro camera no longer restarts during the race.
- Lap times stay in place from lap 5 onwards.

### Sound

- Sound dropouts at 44.1 kHz are gone, and the music list is fixed.
- Race announcements have their own setting. The final lap call comes at the right time on the Dreamcast tracks.

### Two or three players on one PC

- Starts are synchronised, and the timer no longer counts twice.
- An unplugged controller can be plugged back in during a race.

### Setup and updates

- The window shows the steps, a progress bar and the elapsed time. A button lets you stop, and setup then resumes with the same ROM.
- Folders with accents or spaces are accepted.
- **Update** accepts versions 0.15 through 0.18.1. It keeps your ROM, settings, saves and added music, and your Dreamcast disc if it is still in the same place.

[Installation guide](INSTALLATION-EN.md)

### Feedback

Please tell us which file you used, your Windows version, and whether the desktop shortcut launched the game. If you used **Update**, did it keep your saves, language, display settings (including HDR and frame smoothing), and audio settings?

If you use a wheel, pedals, a shifter, or a gamepad, please include the make and model. Take a lap and tell us whether steering, braking, shifting, and buttons still work as you set them up. After an update, did your bindings, calibration, and force feedback still feel the same? If something changed, tell us which setting you had to redo. If everything worked, a short “Updated from 0.17, my wheel settings and saves carried over” helps too. If installation stopped, tell us at which step and include the error message if one appeared.

### Playing the beta

Choose **Night** on the home screen before selecting **Play**. Choose **Day** for a daytime solo race. The preset keeps your VRR preference. G-SYNC and FreeSync are optional. The 120 FPS smoothing target depends on your hardware, display and graphics settings.

Under **Players on this PC**, choose one, two or three players, then **Play**. Local multiplayer runs on Beginner in daylight. Two players need two extended displays. Three players use one display each when available, or three windows on the primary monitor. Player one uses a wheel or the keyboard. Players two and three each use a gamepad. Please include your resolution per player and whether you recorded the race when reporting frame rates.

In **Picture & HUD**, preview a 32:9 or 48:9 panorama, move the minimap, position and lap times, then return to the race with your layout. The separate projection experiment for one driver with three angled monitors currently produces offline comparison frames.

Use **Check for updates** in Settings to check GitHub for newer Windows betas. If one is available, the game offers to open its official download page.

For the offline three-view experiment on Windows, install Pillow for Python and run the following from the source directory. Use the path to your own ROM. The output is one PNG. An optional recorded input file can be supplied with `--inputs`.

```powershell
py -3 tools/triple_screen_preview.py path/to/daytona.exe path/to/daytona.zip preview.png
```
