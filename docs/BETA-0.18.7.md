# Daytona Reborn 0.18.7 · Windows x64
[Français](#français) · [English](#english) · [Tutoriel multijoueur / Local multiplayer video](https://youtu.be/zdI4otbupTE)

## Français

**Appel aux bêta-testeurs.** Vous avez un deuxième écran, trois écrans 4K ou plusieurs volants ? Nous avons besoin de vos retours. Nous n’avons pas trois écrans 4K ni trois volants physiques pour valider ces configurations. Même un essai sur un seul écran avec deux manettes identiques nous aide.

### Ce qui change pour les commandes locales

Dans **Joueurs et commandes**, repérez votre volant en appuyant sur un bouton. Si vous avez configuré un pédalier ou un levier USB séparé et qu’il est détecté, choisissez son joueur dans **Pédales et levier USB**. Les deux accessoires forment un groupe. Ce choix suit le volant quand vous échangez les places et se mémorise séparément à deux et trois joueurs.

1. Commencez avec le retour de force à zéro. Vérifiez que chaque volant ou manette dirige sa seule voiture, puis contrôlez les pédales et le levier. **Ctrl + F4** rappelle le numéro de chaque joueur.
2. Changez de fenêtre entre joueurs pendant la même course. Quand la fenêtre suivante est reconnue comme appartenant à cette course, le volant conserve son retour de force. Si le jeu ne peut pas identifier la fenêtre, ou si vous passez dans une autre application, les forces se coupent par précaution.
3. Si une commande est débranchée, sa direction revient au neutre dès la première lecture. Vérifiez les affectations avant de reprendre. Une autre cabine ne doit pas hériter des accessoires.

Nous avons contrôlé six configurations virtuelles et 13 500 relevés de direction, d’accélérateur et de frein. Il nous manque le matériel pour vérifier plusieurs volants physiques ensemble. Merci de préciser les modèles, les branchements, le joueur concerné et ce qui se passe lors d’un changement de fenêtre.

### Installer la version de test

Fermez le jeu, sauvegardez votre profil et gardez l’ancienne installation. Les deux programmes Windows sont non signés. Comparez les empreintes avec SHA256SUMS.txt. Gardez les protections Windows actives.

- **Daytona-Reborn-Update-x64.exe** retrouve une installation complète de la 0.15 à la 0.18.6. Si nécessaire, indiquez le dossier de la version, son sous-dossier setup ou celui de daytona.exe. La reconstruction locale est normale. Laissez le disque Dreamcast accessible si vous utilisez ses circuits.
- **Daytona-Reborn-Setup-x64.exe** sert à une première installation avec votre propre archive arcade Révision A de 1994, daytona.zip ou daytona.7z. Les données de jeu sont à fournir séparément.

### Un pilote, plusieurs écrans

1. Dans Windows, étendez le bureau et alignez les écrans. Notez la résolution et la mise à l’échelle de chacun. Le jeu doit pouvoir placer un rectangle continu sur le bureau.
2. Dans **Réglages → Image et HUD → Affichage**, décochez **Plein écran**. Choisissez **Taille de la fenêtre** puis **Fenêtre sans bordure**. Essayez 4K (3 840 × 2 160), double 4K (7 680 × 2 160) ou triple 4K (11 520 × 2 160). Sur des écrans différents, ajustez d’abord la fenêtre avec son cadre.
3. **Ctrl + F11** masque ou remet le cadre. **Maj + glisser** déplace la fenêtre sans bordure. **F11** bascule le plein écran. **Ctrl + Maj + F11** rétablit une petite fenêtre avec cadre sur l’écran principal.
4. Comparez la taille réelle affichée à celle demandée. Vérifiez les bords, les raccords, le HUD et la position des clics. Relancez le jeu, puis notez les FPS en course avec **F4**. Si le format déborde, revenez à une taille plus petite.

Panorama est une seule vue plane expérimentale. Les trois perspectives indépendantes pour écrans inclinés et le champ de vision réglable restent à étudier. Le triple 4K a été simulé hors écran. La fluidité sur trois moniteurs physiques reste à mesurer.

### Deux ou trois joueurs sur un PC

1. Branchez les commandes. Pour un volant, vérifiez la direction et les pédales dans **Volants**. À l’accueil choisissez deux ou trois joueurs puis **Jouer**.
2. Dans **Joueurs et commandes**, choisissez **Écran partagé** pour les fenêtres côte à côte sur le premier écran, ou **Un écran par joueur** si vous en avez assez. Attribuez à chacun sa fenêtre et une commande distincte. Le clavier est utilisable par un seul joueur.
3. Appuyez sur un bouton pour reconnaître la bonne commande, même si deux modèles sont identiques. Vérifiez les numéros au départ. **Ctrl + F4** les rappelle sur toutes les vues. Échangez les places au menu puis relancez. Les choix à deux et à trois sont mémorisés séparément.
4. Vérifiez que chaque joueur dirige uniquement sa voiture. Le lanceur permet un retour de force par cabine avec un volant attribué. Les essais à trois utilisent des volants virtuels. Commencez à faible intensité et arrêtez si les forces sont inattendues. Indiquez le modèle et la cabine concernés.

Pour les T598 et TH8A, indiquez le nom détecté et le branchement USB. Comparez l’axe brut et la direction corrigée au centre. Les zones mortes de direction, d’accélérateur et de frein sont séparées. En boîte manuelle, essayez le levier engagé, puis les palettes au point mort.

### Votre retour

[Signaler un problème sur GitHub](https://github.com/yodo113/Daytona-Reborn-Beta/issues/new) ou [commenter la vidéo](https://youtu.be/zdI4otbupTE). Précisez la version, le mode, le nombre de joueurs, les écrans de gauche à droite, leurs résolutions, échelles Windows et fréquences, l’écran principal, la carte graphique, le moteur de rendu, le HDR et les commandes. Décrivez l’étape, le résultat attendu et le résultat obtenu. Si possible joignez une photo recadrée des écrans. Ne partagez ni ROM, ni numéro de série, ni information personnelle.

Merci à EAprima et à toutes les personnes qui nous signalent ces problèmes. Vos essais nous aident à choisir les prochaines corrections.

## English

**Beta testers wanted.** Do you have a second display, three 4K monitors or multiple steering wheels? We do not have a physical triple 4K or three-wheel rig. We also welcome reports from players with two identical gamepads on a single display.

### What changed for local controllers

In **Players and controllers**, press a button to identify your wheel. When a separate USB pedal set or shifter is configured and detected, choose a player under **USB pedals and shifter**. Both accessories are assigned as one group. They follow the wheel when you swap seats. Two- and three-player settings are saved separately.

1. Start with force feedback set to zero. Check that each wheel or gamepad steers only its own car, then check the pedals and shifter. **Ctrl + F4** shows each player number.
2. Switch between player windows during the same race. When the game recognizes the next window as part of that race, it keeps feedback active. If it cannot identify the window, or if you switch to another application, it stops the forces as a precaution.
3. If a controller disconnects, its steering returns to neutral on the first input read. Check assignments before resuming. No other player should take over the accessories.

We checked 13,500 steering, throttle and brake samples across six virtual setups. We lack the hardware to validate multiple physical wheels together. Please tell us the models, connections, player number and what happens when you switch windows.

### Install the test build

Close the game, back up your profile and keep your previous installation. Both Windows programs are unsigned. Compare their hashes with SHA256SUMS.txt and keep Windows protections enabled.

- **Daytona-Reborn-Update-x64.exe** looks for a complete installation from 0.15 through 0.18.6. If prompted, select the version folder, its setup subfolder or the folder containing daytona.exe. A local rebuild is expected. Keep your Dreamcast disc accessible if you use those tracks.
- **Daytona-Reborn-Setup-x64.exe** is for a new installation. Provide your own 1994 Revision A arcade archive, daytona.zip or daytona.7z. Game data is supplied separately.

### One driver across displays

1. Extend your Windows desktop and line up the displays. Record the resolution and scaling of each. The game needs a continuous rectangle across the desktop.
2. Open **Settings → Picture and HUD → Display**, turn **Fullscreen** off, then choose **Window size** and **Borderless window**. Try one 4K display (3840 × 2160), two (7680 × 2160) or three (11520 × 2160). With mixed displays, try resizing the framed window first.
3. **Ctrl + F11** toggles the frame. **Shift + drag** moves a borderless window. **F11** toggles fullscreen. **Ctrl + Shift + F11** recovers a small framed window on your main display.
4. Compare the reported window size with the requested size. Check edges, seams, HUD placement and click alignment. Restart the game and check race performance with **F4**. Use a smaller size if the selected preset does not fit.

Panorama currently uses one experimental flat view. Separate projections for angled panels and an adjustable field of view are still under consideration. The triple 4K size has been simulated off screen. Performance on three physical monitors remains unverified.

### Two or three players on one PC

1. Connect controllers and check steering and pedals in **Wheels** first. Choose two or three players on the home screen, then **Play**.
2. In **Players and controllers**, choose **Shared screen** for side-by-side windows on your first display, or **One display per player** if enough monitors are connected. Assign each player a window and a distinct controller. Only one player can use the keyboard.
3. Press a button to identify a controller, even when two are identical. Check the numbers at the start. **Ctrl + F4** shows them again across all windows. Swap positions in the menu and restart. Two- and three-player assignments are saved separately.
4. Make sure each controller moves only its own car. The launcher allows force feedback per cabinet with an assigned wheel. Three-wheel tests used virtual devices. Start at low force and stop if feedback is unexpected. Tell us which wheel and player were affected.

For the T598 and TH8A, include the device name shown and how it connects. Compare raw and corrected steering near the center. Steering, throttle and brake have separate dead zones. Try holding a gear on the H-pattern shifter, then use paddles with the lever in neutral.

### Tell us what happened

[Report an issue on GitHub](https://github.com/yodo113/Daytona-Reborn-Beta/issues/new) or [comment on the tutorial](https://youtu.be/zdI4otbupTE). Include the version, mode, player count, displays from left to right, resolution, scaling, refresh rate, main display, GPU, renderer, HDR and controller models. Describe the step, expected behavior and actual result. A cropped photo of the displays helps. Leave out ROMs, serial numbers and personal details.

Thanks to EAprima and everyone sharing feedback. Your tests help us decide what to fix next.
