# Daytona Reborn 0.18.4 · Bêta Windows x64

## Français

Fermez Daytona et sauvegardez votre profil avant de commencer. Conservez l’ancienne installation jusqu’à la vérification des sauvegardes et des commandes.

- **Daytona-Reborn-Update-x64.exe** reprend votre ROM arcade depuis une installation complète compatible de 0.15 à 0.18.3. Indiquez le dossier de version, son sous-dossier setup ou le dossier de daytona.exe. Si plusieurs copies sont détectées, précisez le sous-dossier. La nouvelle version se construit à côté.
- **Daytona-Reborn-Setup-x64.exe** prépare une installation neuve. Choisissez votre archive arcade Révision A de 1994, daytona.zip ou daytona.7z. Les outils manquants peuvent être téléchargés et le jeu est compilé localement. Les données de jeu restent à fournir par le joueur.
- **Assistance et mode sans échec** est le second raccourci. En cas d’écran noir, essayez Direct3D 12 ou Vulkan en fenêtre, sans HDR, avec un profil temporaire. Le drapeau ouvre onze langues. Compatibilité regroupe les contrôles, la recherche de mises à jour et le profil facultatif Éclat dynamique NVIDIA. Avec le HDR10 du jeu, gardez le HDR Windows nécessaire à l’écran et évitez d’ajouter une autre conversion HDR. Le bouton NVIDIA et Alt + F3 peuvent agir sur le même filtre.

Les deux installateurs Windows ne sont pas signés. Téléchargez-les depuis la publication GitHub du projet et comparez leur SHA-256 à celui de SHA256SUMS.txt. Dans **Compatibilité**, le diagnostic avancé Direct3D 12 utilise D3d12info. Le bouton **Installer** propose son téléchargement depuis GitHub (environ 5 Mo). Après confirmation, l’assistance vérifie l’archive et les fichiers. Vous pouvez ensuite lancer le test. Cet outil est facultatif.

### Garage

À l’accueil en solo, ouvrez **Voitures** entre **Volants** et **Quitter**. Sélectionnez **Saturn**, **Saturn CCE** ou **Dreamcast**. **Choisir le disque** apparaît au centre pour une voiture absente. Le choix du circuit reste indépendant de la voiture. Le jeu arcade fonctionne seul. Pour les voitures supplémentaires, utilisez Direct3D 12 ou Vulkan en solo. Gardez le jeu ouvert pendant l’import. Le bouton de sélection devient disponible quand la voiture est prête.

| Famille | Données vérifiées sur le fixe | Résultat |
|---|---|---|
| Saturn | Daytona USA Europe, version 1.000 | 10 livrées Gallop |
| Saturn CCE | Championship Circuit Edition USA, version 1.001 | 9 voitures dont Magic et leurs variantes de dégâts |
| Dreamcast | USA MK-51037 V1.004 | 5 voitures, indépendantes des pistes |

**Saturn.** Le lecteur vérifie les fichiers du disque et la structure des véhicules. Les autres éditions européennes, américaines et japonaises restent à confirmer. Formats essayés sur les données des deux disques de référence, dont ZIP, 7z, CUE avec BIN, BIN brut, ISO, IMG et CHD v5 compressé. Un ZIP ou un 7z peut aussi contenir un seul CHD. Prévoyez dans ce cas de l’espace temporaire pour ce fichier. Pour CCD et MDS, conservez le fichier IMG ou MDF correspondant à côté. Pour RAR, la lecture dépend de l’extracteur disponible. En cas d’échec, décompressez localement et choisissez la feuille CUE. Les variantes de formats et de compression ne sont pas toutes testées. En cas de refus, vérifiez l’édition et le fichier garage-import.log à côté de daytona.exe.

**Dreamcast.** Les voitures et les cinq pistes de jour nécessitent une image américaine compatible. Choisissez un CHD compatible, un CUE avec sa piste 3, un ZIP contenant cette paire ou le 7z américain standard. L’import peut télécharger les outils de conversion. Pour les pistes, ouvrez **Réglages → Jeu → Circuits Dreamcast**. Laissez la fenêtre de travail ouverte. La progression correspond à l’étape en cours. Quittez Daytona uniquement à la demande du programme, attendez sa confirmation et relancez le jeu. Vérifiez que les huit circuits sont proposés. Consultez dreamcast-import.log si nécessaire.

### Points à essayer

- Sur les cinq pistes Dreamcast, vérifiez la stabilité des ombres, le contact des roues, les vitrages des adversaires et l’arrêt aux stands. Une fois le service terminé, reprenez le volant pour rejoindre la piste.
- Sur les trois circuits arcade, observez l’éclairage des voies et des boxes de nuit, les halos jaunes et la visibilité des mécaniciens.
- Vérifiez les quatre vues du garage, la lunette arrière, son opacité et la cage, ainsi que les dégâts de la voiture et la réparation. Les seuils de tonneau sont conservés. Pour un retour utile, précisez voiture, circuit, boîte, vitesse au moment du choc, sens de l’impact, présence d’un adversaire et résultat.
- Précisez votre GPU, le pilote, Direct3D 12 ou Vulkan et l’état du HDR. Les essais automatisés sur le fixe ont utilisé une fenêtre SDR. Les configurations AMD, Intel et le plein écran HDR restent à valider. Ne joignez aucune ROM.

---

## English

Close Daytona and back up your profile. Keep your previous installation until you have checked saves and controls. **Update** reuses a compatible installation from 0.15 through 0.18.3 and builds in a separate directory. Select the version folder, its setup subfolder or the game folder. **Setup** needs your own 1994 arcade Revision A archive, daytona.zip or daytona.7z. Missing tools may be downloaded. The game is built locally.

**Support and Safe Mode** is the second desktop shortcut. The flag opens eleven languages. If the game shows a black screen, try windowed Direct3D 12 or Vulkan in a temporary profile without HDR. Compatibility provides diagnostics, update checks and an optional NVIDIA Dynamic Vibrance profile. Avoid extra HDR conversions on top of native HDR10 and Windows HDR. Check for duplicate vibrance processing.

The two Windows installers are unsigned. Download them from the project’s GitHub release and compare their SHA-256 hashes with SHA256SUMS.txt. In **Compatibility**, the optional Direct3D 12 diagnostic uses D3d12info. **Install** offers a download from the upstream GitHub release (about 5 MB). After confirmation, the assistant verifies the archive and files. You can then run the test.

### Cars and tracks

On the solo home screen, open **Cars** between **Wheels** and **Quit**. Select **Saturn**, **Saturn CCE** or **Dreamcast**. **Choose disc** appears in the middle for a missing car. Leave the game open until the preview appears. Car imports are optional and independent of track selection. Use Direct3D 12 or Vulkan in solo mode.

- **Saturn** was tested with the European edition 1.000 for ten Gallop liveries. **Saturn CCE** was tested with the US Championship Circuit Edition 1.001 for nine cars including Magic and their damage models. Other regional revisions remain unconfirmed. The importer checks the actual car data. Tested inputs include ZIP, 7z, CUE with BIN, raw BIN, ISO, IMG and compressed v5 CHD. A ZIP or 7z can also contain a single CHD. Allow temporary space for that file. Keep CCD with IMG and MDS with MDF. RAR depends on the available extractor. If necessary, unpack locally and select the CUE. See garage-import.log for errors.
- **Dreamcast** needs the US MK-51037 V1.004 disc for the five cars and optional five daytime tracks. Use a supported CHD, CUE with Track 3, ZIP containing that pair or the standard US 7z. Conversion tools may be downloaded. To add tracks, use **Settings → Game → Dreamcast tracks**. Keep the processing window open. Progress applies to the current step. Exit Daytona only when prompted, wait for confirmation and restart. Check for eight tracks. See dreamcast-import.log for errors.

### Feedback

Check wheel contact, shadows, glass, pit service and repairs on the five Dreamcast tracks. Take control after service. On the three arcade tracks, check night lighting on the approach and in the pit box. Try the four cameras, rear glass opacity and cage. Rollover thresholds are unchanged. For crashes, report the track, car, gearbox, speed at impact, angle, nearby cars and what happened. Include the GPU, driver, renderer and HDR settings. Automated desktop runs used windowed SDR. Real AMD and Intel hardware and fullscreen HDR need further testing. Never attach ROMs.
