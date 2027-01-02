[Assistance et mode sans échec · bêta 0.18.7](ASSISTANCE-WINDOWS.md)

# Daytona Reborn 0.18.7 bêta sous Windows

Fermez le jeu et faites une copie de votre profil avant la mise à jour. Dans les [téléchargements de la bêta](https://github.com/yodo113/Daytona-Reborn-Beta/releases/tag/v0.18.7-beta), choisissez **Setup** pour une première installation ou **Update** pour les versions 0.15 à 0.18.6. Update recherche votre ROM et vous demande le dossier du jeu si nécessaire. La nouvelle version reprend votre profil et vos musiques ajoutées. Si votre disque Dreamcast est toujours au même endroit, il est repris aussi. Gardez l’ancienne installation jusqu’à ce que vous ayez vérifié vos sauvegardes et vos commandes.

Pour jouer en ligne, utilisez la même version sur tous les postes. Sur Direct3D 12, les reflets sur les vitres se règlent dans Améliorations. Ils sont désactivés par défaut.

## Windows · Fenêtre panoramique expérimentale

Pour tester les commandes de plusieurs joueurs, consultez aussi le [guide des essais 0.18.7](BETA-0.18.7.md). Le panoramique ci-dessous concerne le mode solo.

1. Dans Windows, choisissez **Étendre ces affichages** et alignez les écrans de gauche à droite. Le panorama doit tenir sur une zone continue du bureau. Les écrans peuvent avoir des tailles différentes.
2. Dans **Réglages → Image et HUD → Affichage**, décochez **Plein écran**. Sélectionnez **Fenêtre sans bordure** pour retirer le cadre tout en restant sur le bureau.
3. **Taille de la fenêtre** règle aussi le format du jeu. Les choix sont **4K** (3 840 × 2 160, 16:9), **2 × 4K** (7 680 × 2 160, 32:9) et **3 × 4K** (11 520 × 2 160, 48:9). Si un format ne tient pas, choisissez une taille plus petite ou redimensionnez la fenêtre standard avec le cadre visible.
4. Pour afficher la scène à la résolution de la fenêtre, utilisez le rendu matériel Direct3D 12 avec la résolution native. Les préréglages de taille ne changent ni le moteur de rendu ni le HDR.

**Ctrl + F11** masque ou rétablit le cadre en mode fenêtré. Maintenez **Maj** et faites glisser la souris pour déplacer la fenêtre sans bordure. **F11** reste la commande du plein écran. **Ctrl + Maj + F11** quitte le plein écran, rétablit le cadre, recentre une petite fenêtre sur l’écran principal et remet le format automatique.

Le choix du cadre et le préréglage sont mémorisés. Au démarrage en fenêtre, si le panorama ne tient plus sur le bureau, le jeu revient à une fenêtre standard. Les positions et tailles manuelles ne sont pas enregistrées. Il s’agit d’une vue panoramique plane pour un pilote. Les écrans inclinés et le champ de vision réglable demandent des travaux séparés.

## Importer les voitures

Ouvrez **Voitures** à l’accueil et choisissez **Saturn**, **Saturn CCE** ou **Dreamcast**. Cliquez sur **Choisir le disque** et sélectionnez votre propre image. Les véhicules de cette édition apparaissent ensemble. Pour les formats et les régions testées, consultez le [guide de la bêta](BETA-0.18.7.md). Le choix du circuit reste indépendant. En cas de refus, gardez le fichier et consultez le journal local **garage-import.log**.

## Choisir trois ou huit circuits

Utilisez votre exemplaire de **Daytona USA arcade Révision A de 1994** (daytona.zip ou daytona.7z). L’édition Deluxe daytona93 est incompatible. Renommer une archive ne modifie pas son contenu.

Choisissez **Non** pour les trois circuits de base ou **Oui** pour cinq circuits de plus en **solo de jour**. Utilisez votre image de **Daytona USA Dreamcast USA MK-51037 V1.004** avec sa piste 3 haute densité. La conversion nécessite Python 3.12 ou ultérieur. Conservez la source pour l’installation et les futures mises à jour.

- **ZIP**. Conservez ensemble un seul fichier CUE et les pistes associées. En cas de doute, extrayez l’archive et sélectionnez le CUE.
- **7z**. Gardez `Daytona USA (USA).cue` et `Daytona USA (USA) (Track 3).bin` à la racine de l’archive.
- **CUE**. Placez la piste 3 brute MODE1/2352 à côté du fichier CUE.
- **CHD**. Sélectionnez directement l’image du disque.

## Ajouter les circuits après installation

1. Dans **Réglages → Jeu**, vérifiez la ROM arcade. Sous **Circuits Dreamcast**, cliquez sur **Choisir un disque Dreamcast…** et sélectionnez votre image américaine dans l’un des formats ci-dessus.
2. Cliquez sur **Ajouter les 5 circuits Dreamcast**. Laissez le disque accessible. La première préparation télécharge les outils manquants et construit une version à huit circuits dans un dossier temporaire. Prévoyez plusieurs minutes, une connexion et de l’espace libre. Vous pouvez suivre la progression dans `dreamcast-import.log` à côté du jeu.
3. Quand le jeu vous le demande, quittez Daytona et attendez la confirmation avant de le relancer. Le jeu sauvegarde l’exécutable d’origine sous `daytona-arcade-backup.exe`. Votre ROM arcade et votre profil restent en place.
4. Au retour, vérifiez **5/5** et utilisez **Vérifier les circuits** pour contrôler les fichiers. Choisissez ensuite un circuit en solo de jour. En cas d’erreur, conservez les fichiers et consultez le journal avant de réessayer.

Après l’installation, ouvrez **Daytona Reborn 0.18.7** et choisissez votre circuit sous **Jouer**. Pour votre musique, sélectionnez un dossier dans **Réglages → Son**.

[Nouveautés et modes de jeu](PROCHAINE-MISE-A-JOUR-WINDOWS.md)

## Installer la bêta Windows

Daytona Arcade Native est une édition PC de *Daytona USA* (Sega Model 2,
Revision A, 1994). Elle s'appuie sur la recompilation statique
[daytona-arcade-recomp](https://github.com/alphanu1/daytona-arcade-recomp)
d'alphanu1, et y ajoute un menu PC, l'écran large, une distance d'affichage
allongée et un décor en volume.

**Aucune donnée du jeu n'est fournie.** Le jeu est reconstruit sur votre
ordinateur, à partir de **votre propre copie** de la ROM. Pour Windows x64, utilisez **Daytona-Reborn-Setup-x64.exe** dans le dossier de la bêta. Ouvrez l’installateur et sélectionnez votre archive Revision A. La préparation initiale télécharge les outils nécessaires et construit le jeu. Gardez la fenêtre de préparation ouverte. À la fin, utilisez le raccourci indiqué par l’installateur sur le bureau. Les étapes ci-dessous permettent de construire manuellement la même version depuis les sources.

## Prérequis pour une première installation sur Windows x64

Prévoyez votre archive personnelle de *Daytona USA* Revision A, une connexion Internet et du temps pour la première installation. Daytona Reborn compile le jeu sur votre PC. Ouvrez l’installateur et choisissez votre ROM. Si un outil manque, l’installateur utilise **WinGet** pour le télécharger. Si Windows ne trouve pas WinGet, installez ou mettez à jour l’application Microsoft qui le fournit, puis reprenez l’installation. [Obtenir WinGet auprès de Microsoft](https://aka.ms/getwinget)

L’installateur vérifie la présence de **Git, CMake, Ninja et Python 3**, puis celle des **outils de génération Visual Studio 2022 pour C++**, avec **Clang et le SDK Windows**. Les outils de génération suffisent pour cette étape, même si vous n’avez jamais installé l’éditeur Visual Studio. Sur un Windows vierge, le SDK installe ses composants un par un et cette étape peut être longue. Gardez la fenêtre de préparation ouverte. Les outils déjà détectés sont réutilisés.

Depuis la 0.18, l’installation est plus rapide : sur notre PC d’essai (Core i5-14500, outils déjà installés), elle passe de 11 min 23 à 3 min 49, ou 5 min 37 avec les circuits Dreamcast. La fenêtre montre l’étape en cours. Sur un Windows vierge, il faut en plus installer les outils, ce qui peut prendre des heures : notre essai, fait avec une version précédente, avait duré environ quatre heures. Une fois le raccourci créé, ouvrez **Daytona Reborn 0.18.7** depuis le bureau.

Depuis la 0.16.4, la fenêtre de préparation affiche une ligne par minute pendant l’installation des outils de génération : elle n’est pas bloquée, ne la fermez pas. Si l’installation a été interrompue (fenêtre fermée, PC éteint, coupure d’Internet), relancez Setup : il reprend l’installation inachevée des outils. Si Windows Installer reste occupé par l’installation interrompue, Setup vous demande de redémarrer Windows, puis reprend tout seul après le redémarrage.

## Mettre à jour depuis les bêtas 0.13 et 0.14

La 0.13 ne recherche pas les nouvelles versions. Pour passer à la bêta suivante sous Windows, ouvrez la [liste officielle des bêtas](https://github.com/yodo113/Daytona-Reborn-Beta/releases). Vérifiez le numéro de version en tête de la publication et ouvrez la rubrique **Assets**. Téléchargez **Daytona-Reborn-Setup-x64.exe**.

Fermez le jeu avant d’ouvrir l’installateur. Gardez votre installation actuelle, votre profil et votre archive personnelle de *Daytona USA* Revision A. Si l’installateur demande la ROM, sélectionnez cette archive. Une fois la préparation terminée, lancez le jeu depuis le raccourci indiqué par l’installateur et vérifiez que vous retrouvez votre langue, vos réglages et votre partie sauvegardée.

## Allée de cerisiers sur Expert

Dans les réglages graphiques, cochez **Décor en volume**, quittez le jeu puis relancez-le. Les ombres du soleil utilisent Direct3D 12 et une carte compatible ray tracing. Quelques pétales peuvent encore apparaître sur la lunette arrière pendant un dérapage.

## Couleurs en jeu avec une GeForce RTX

Dans NVIDIA App, activez la superposition et les filtres de jeu. En course, appuyez sur **Alt + Z → Filtres de jeu** ou sur **Alt + F3**, sélectionnez votre profil puis **RTX Dynamic Vibrance** si le filtre est proposé. Réglez son intensité à votre goût. La case intégrée à Daytona est grisée dans la bêta 0.15. Le HDR10 du jeu se règle séparément.

## Si l’installation de la 0.13 s’est arrêtée après le choix de la ROM

Si le journal `setup.log` contient `Install App Installer from the Microsoft Store to install Git.Git`, Windows n’a pas trouvé WinGet au moment d’installer Git. Installez ou mettez à jour **Programme d’installation d’application** depuis le Microsoft Store, puis ouvrez une nouvelle fenêtre PowerShell et tapez `winget --version`. La commande doit afficher un numéro de version. [Guide WinGet de Microsoft](https://learn.microsoft.com/fr-fr/windows/package-manager/winget/)

Pour terminer l’installation de la **0.13** avec son raccourci Bureau, rouvrez son exécutable d’installation et sélectionnez de nouveau votre ROM. Cet exécutable crée le raccourci après la compilation.

## Pour compiler manuellement depuis les sources

1. **Windows 10 ou 11, 64 bits**, avec une connexion internet pour la
   première installation et de l’espace libre pour les outils C++ et la compilation.
2. **Une carte graphique compatible Direct3D 12**, recommandée. Le jeu
   fonctionne aussi sans, mais les améliorations visuelles demandent
   Direct3D 12.
3. **Votre ROM *Daytona USA* Revision A**, au format MAME `daytona.zip` ou
   `.7z`. Elle doit contenir `epr-16722a.12`, `epr-16723a.13`,
   `epr-16724a.6` et `epr-16725a.7`. Les autres versions de Daytona USA
   sont refusées, même renommées.
4. **Git**. Dans PowerShell :

       winget install --id Git.Git --exact --source winget

   Fermez ensuite PowerShell et rouvrez-le.

## 1. Télécharger le projet

Dans PowerShell, placez-vous dans le dossier de votre choix, puis tapez :

    git clone https://github.com/yodo113/Daytona-Reborn-Beta.git
    cd Daytona-Reborn-Beta

Toutes les commandes suivantes se tapent depuis ce dossier.

## 2. Mettre votre ROM en place

Créez le dossier `roms` et copiez-y votre ROM, nommée **exactement**
`daytona.zip` (ou `daytona.7z`) :

    mkdir roms
    copy C:\chemin\vers\votre\daytona.zip roms\daytona.zip

Le dossier `roms` reste sur votre ordinateur : il n'est jamais envoyé nulle
part.

## 3. Construire le jeu

    .\setup.cmd

(ou double-cliquez sur `setup.cmd`. Il contourne le blocage des scripts
PowerShell de Windows ; le journal complet va dans `setup.log`.)

La première fois, l'installation télécharge les outils nécessaires (CMake,
Python, Visual Studio Build Tools avec Clang). Windows peut vous demander
une autorisation pour les installer. Elle recompile ensuite le jeu à
partir de votre ROM et le construit. Comptez de quelques minutes à plus
d'une demi-heure, selon votre machine et votre connexion.

Si un message indique que Python « n'est pas encore dans le PATH », fermez
PowerShell, rouvrez-le, puis relancez la même commande.

C'est terminé quand s'affiche `== Done`, suivi de la commande à lancer pour
jouer.

## 4. Jouer

Lancez la commande indiquée à la fin de l'installation :

    build-daytona\Release\daytona.exe

Un menu s'ouvre :
choisissez le mode de jeu, la boîte de vitesses, puis **Jouer**.

### Les réglages (bouton « Réglages »)

Dans **Réglages**, le menu **Langue / Language** en haut de la fenêtre
change la langue de l'interface.

Dans la partie **Affichage**, **Format de l'image** : **Arcade 4:3** pour
l'image de la borne (centrée, avec des bandes sur un écran large),
**Automatique** pour la forme de la fenêtre, ou 16:10, 16:9, 21:9.

Pour profiter des améliorations, choisissez d'abord **Rendu : Matériel**
dans les réglages d'affichage. Le réglage par défaut, **Logiciel**, calcule
la 3D exactement comme la carte d'arcade ; les améliorations sont prévues
et vérifiées avec le rendu **Matériel** (Direct3D 12).

Dans la partie **Améliorations** :

- **Distance d'affichage** : plus loin, le décor apparaît plus tôt.
- **Décor en volume** : sapins en volume, tribunes pleines, piliers sous le
  pont de Dinosaur Canyon. Pris en compte au prochain lancement.
- **Voitures adverses toujours détaillées** : le modèle le plus détaillé à
  toutes les distances. Sur la borne, une voiture change de modèle selon sa
  distance et le nombre de voitures proches, et ce changement se voit.
  Pris en compte au prochain lancement.
- **Lissage 120 images/s (expérimental)** : images intermédiaires entre
  celles du jeu, pour un mouvement plus fluide sur un écran à 120 Hz ou
  plus. Demande le rendu Matériel et le mode de dessin « Double tampon ».
  Pris en compte au prochain lancement.
- **Couleurs de l'écran** : les couleurs telles qu'une borne à tube les
  montrait (rendu Matériel).

- Les nouveaux profils utilisent les couleurs **Borne** (gamma 2,4).
- Dans **Réglages**, **Affichage**, activez les **Ombres du soleil (ray
  tracing, expérimental)** uniquement si vous souhaitez les essayer. Il faut
  Direct3D 12 avec DXR 1.1 et un redémarrage. La lumière du ciel est facultative. Le jeu détecte la prise en charge du DXR par la carte et son pilote. Le mode développeur NVIDIA peut rester désactivé.
- Le menu **Audio** permet de choisir la musique. Les noms des fichiers
  nécessaires pour Saturn / Windows et Dreamcast figurent dans les
  [notes de version](NOTES-BETA-FR.md#fichiers-de-musique-locaux).

Le volant, la manette et le clavier se règlent dans la même fenêtre.

## En cas de problème

- Le guide détaillé (en anglais), avec les erreurs courantes :
  [getting-started.md](getting-started.md).
- Signalez un problème sur la page *Issues* du projet sur GitHub. Indiquez
  votre version de Windows, votre carte graphique, et la fin du texte
  affiché par `setup.ps1`.
