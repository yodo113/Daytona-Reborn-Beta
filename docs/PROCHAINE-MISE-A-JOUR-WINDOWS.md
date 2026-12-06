# Daytona Reborn 0.16.4 bêta pour Windows

## Nouveautés à essayer

L’accueil propose le choix Jour/Nuit et la boîte automatique ou manuelle. Dans Réglages → Image et HUD, choisissez le panorama 32:9 ou 48:9 et placez la minicarte, les temps et la position sur l’aperçu. Le profil mémorise ces positions. Le menu musique propose les créations de Retro Upgrade Atelier. Les balises de nuit guident l’entrée des stands.

Dans « Joueurs sur ce PC », choisissez le nombre de pilotes puis « Jouer ». À deux ou à trois, la course se déroule sur Beginner de jour. J1 utilise le clavier ou un volant. J2 et J3 utilisent chacun leur manette. Le mode à trois est expérimental. Avec moins de trois écrans, ses trois fenêtres se partagent l’écran principal.

## Mesures des versions précédentes

**Mode Nuit.** Le préréglage respecte le choix VRR du joueur. G-SYNC et FreeSync sont facultatifs. Sur écran à fréquence fixe, laisser l’option VRR décochée. [Annonce Nightona sur GitHub](https://github.com/yodo113/Daytona-Reborn-Beta/issues/10).

Sur le PC d’essai, en Natif direct, HDR10, ombres par lancer de rayons et lissage 120 FPS, les deux passages d’une minute sur Expert ont donné 104,2 et 119,5 FPS affichés en moyenne avec l’option VRR décochée, puis 119,0 et 119,3 FPS sur les deux essais avec l’option cochée. Ces mesures concernent l’option du jeu sur un seul écran.

Sur Expert de nuit, un essai en solo a donné **75,1 images affichées par seconde en moyenne sur une minute** sur le PC de test, en HDR10 avec lissage 120 FPS et ombres par lancer de rayons. Le lissage vise 120 FPS. La cadence effective dépend de la configuration et du passage. Ce rendu est conservé pour la mise à jour.

Sur Beginner à deux, chaque joueur voit l’accueil PC pendant la connexion, puis la course au format paysage de son écran. Le lissage vise jusqu’à 120 images/s par écran. Sur le PC d’essai, un passage de quinze secondes avec commandes simulées a donné 114 images/s sur l’écran large HDR10 et 116 sur l’écran SDR en orientation portrait.

## Downloads and feedback

### English notice for the release page

**Daytona Reborn 0.16.4 beta for Windows is in testing.** Did everything work on your PC? We’d love to hear that too. A quick “Setup worked on Windows 11” tells us which setups are working for players. Thanks for taking a moment to let us know.

Choose **Setup** for a first installation or **Update** if you already have Daytona Reborn 0.15, 0.16, 0.16.1, 0.16.2 or 0.16.3.

Please tell us which file you used, your Windows version, and whether the desktop shortcut launched the game. If you used **Update**, did it keep your saves, language, display settings (including HDR and frame smoothing), and audio settings?

If you use a wheel, pedals, a shifter, or a gamepad, please include the make and model. Take a lap and tell us whether steering, braking, shifting, and buttons still work as you set them up. After an update, did your bindings, calibration, and force feedback still feel the same? If something changed, tell us which setting you had to redo. If everything worked, a short “Updated from 0.15, my wheel settings and saves carried over” helps too. If installation stopped, tell us at which step and include the error message if one appeared.

### Playing the beta

Choose **Night** on the home screen before selecting **Play**. Choose **Day** for a daytime solo race. The preset keeps your VRR preference. G-SYNC and FreeSync are optional. The 120 FPS smoothing target depends on your hardware, display and graphics settings.

Under **Players on this PC**, choose one, two or three players, then **Play**. Local multiplayer runs on Beginner in daylight. Two players need two extended displays. Three players use one display each when available, or three windows on the primary monitor. Player one uses a wheel or the keyboard. Players two and three each use a gamepad. Please include your resolution per player and whether you recorded the race when reporting frame rates.

In **Picture & HUD**, preview a 32:9 or 48:9 panorama, move the minimap, position and lap times, then return to the race with your layout. The separate projection experiment for one driver with three angled monitors currently produces offline comparison frames.

Use **Check for updates** on the home screen to check GitHub for newer Windows betas. If one is available, the game offers to open its official download page.

For the offline three-view experiment on Windows, install Pillow for Python and run the following from the source directory. Use the path to your own ROM. The output is one PNG. An optional recorded input file can be supplied with `--inputs`.

```powershell
py -3 tools/triple_screen_preview.py path/to/daytona.exe path/to/daytona.zip preview.png
```
