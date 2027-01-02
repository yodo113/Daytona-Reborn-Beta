# Rendu neuronal Magpie sous Windows

La révision Windows de Daytona propose cette option dans **Réglages → Image et HUD**. Le réglage est enregistré dans le profil de jeu. Il est indépendant du préréglage graphique Performance. Le profil Basique revient à Original.

| Choix | Traitement | Exemple en 3440 × 1440 |
| --- | --- | --- |
| Original | Aucun processus Magpie lancé par Daytona | 3440 × 1440 |
| Neuronal Performance | Chaque dimension est réduite de moitié pour le filtre | Entrée 1720 × 720, sortie 3440 × 1440 |
| Neuronal Qualité | Le filtre traite la taille d’origine | Entrée et sortie 3440 × 1440 |

Le jeu continue de calculer sa propre image à la résolution choisie. Magpie applique le filtre DLSSNR à la fenêtre entière, y compris aux menus et aux instruments. Aucune génération d’images n’est demandée. Le compteur F4 mesure le jeu avant ce traitement. Même en Performance, une carte puissante peut descendre sous 60 FPS. Pour retrouver le rendu habituel, choisir Original et ramener l’éclat natif à zéro.

## Préparation facultative

Cette intégration expérimentale est limitée au rendu matériel Direct3D 12 sur RTX sous Windows. La reconnaissance du nom de la carte ne garantit ni la prise en charge du filtre par le pilote, ni le débit obtenu. Le jeu n’installe rien au démarrage. Le module Windows tiers est non signé. Son empreinte identifie l’archive utilisée pour les essais.

1. Fermer Daytona et Magpie. Utiliser le paquet x64 de [Magpie Experimental 0.7.2 hotfix](https://github.com/SAOG0721/Magpie/releases/tag/v0.7.2-hotfix-experimental) si l’on accepte d’exécuter ce programme.
2. Depuis les sources, utiliser Python avec l’archive locale puis le chemin de l’exécutable du jeu.

```powershell
python scripts/prepare_magpie.py "chemin\Magpie-Experimental-x64.zip" "chemin\daytona.exe"
```

3. Lancer le jeu, choisir le mode et garder sa fenêtre au premier plan pendant le chargement. L’état affiché dans le menu indique si la fenêtre de sortie externe a été détectée. En cas de doute, vérifier le journal Magpie dans le sous-dossier portable. Rechercher la création de la fonction DLSSNR, la résolution d’entrée et, en HDR, l’activation HDR vers HDR. Une perte de focus peut interrompre la capture.

Le script vérifie le SHA-256 avant extraction et refuse de remplacer un dossier existant. Le dossier voisin `Magpie-Daytona` est réservé au jeu. Daytona y écrit un profil portable pour son propre chemin d’exécutable. Si une autre instance de Magpie est détectée, le jeu garde le rendu d’origine. Fermer cette autre instance puis repasser par Original avant de réessayer.

Daytona arrête son processus à la fermeture ou au changement de mode. Pour retirer le module, quitter le jeu puis retirer uniquement ce dossier dédié. En cas de difficulté avant l’accueil, choisir le mode sans échec de l’assistant ou remettre `magpie_mode=original` dans le profil concerné, jeu fermé.

## Éclat dynamique natif

Dans **Réglages → Image et HUD**, le curseur **Éclat dynamique natif** reste disponible en modes Original, Neuronal Performance et Neuronal Qualité. Choisir 60 % pour le réglage testé ou 0 % pour retrouver la couleur de base. Pour une comparaison neutre, laisser la saturation générale à 100 %. La valeur est mémorisée sous la clé historique `magpie_vibrance` pour rester compatible avec les sauvegardes vidéo et l’ancienne copie. Les profils ne contenant pas cette clé partent à zéro.

Le jeu applique une seule fois la correction à la lumière linéaire pendant la composition Direct3D 12, après la courbe d’affichage et avant le codage HDR10. Le profil Magpie contient uniquement le filtre neuronal. Le curseur ajuste directement les couleurs sans redémarrer le processus. Le traitement neuronal peut modifier à son tour la couleur et la luminosité. En SDR, la correction est expérimentale.

La correction de couleur est compilée dans le jeu. Elle reste utilisable sans installer Magpie. Compiler avec `M2_RTX_DYNAMIC_VIBRANCE=OFF`. Si le filtre de couleur NVIDIA est détecté comme actif, Daytona suspend le sien. En cas d’état inconnu, vérifier Alt + F3 avant de confirmer manuellement pour la session. La vérification est en lecture seule. Les profils de secours restent sans effet.

Pour reconstruire les shaders, exécuter `python scripts/build_hdr10_shaders.py --dxc <chemin-vers-dxc>`. La formule se trouve dans `scripts/DaytonaGrade.hlsli` et le point d’application dans `src/app/gpu/hdr10_compose.hlsl`.

## Préserver les couleurs de Daytona

En mode neuronal, la case **Préserver les couleurs de Daytona** est cochée par défaut. Elle agit dans le profil local de Magpie et se mémorise dans le profil du joueur sous `magpie_preserve_color`. La décocher rétablit les paramètres neuronaux précédents. Le mode Original et le curseur d’éclat natif restent indépendants de cette case.

La compensation annule la modification chromatique du résidu neuronal et conserve 10 % de ses variations sur les grandes surfaces. Le gain des détails reste à sa valeur standard. Il ne s’agit pas d’augmenter le curseur de 10 points. Le mode Performance en HDR10 est la référence d’essai. L’option ne modifie aucun paramètre du pilote.

## Contrôles

- Mesurer séparément les présentations DXGI de Daytona et de Magpie sur le même intervalle. Vérifier le premier plan, le nombre de tours, le format HDR et l’absence de génération d’images. Écarter les essais interrompus.
- Vérifier la sauvegarde des trois valeurs, la lecture des profils précédents et le retour au rendu d’origine après un réglage invalide.
- Tester l’absence du module et le profil de secours. Les ROM, les fichiers de jeu convertis et le module tiers restent hors des sources.

Le traitement intervient après le rendu décrit dans [Geometry (TGP) and rendering](daytona-usa-recomp-design.md#geometry-tgp-and-rendering).

## Régularité en mode Performance

Dans **Réglages → Image et HUD**, le choix **Neuronal Performance** propose **Stabiliser le débit (82 FPS avant Magpie)**. La case est cochée par défaut dans cette copie d’essai. La décocher rétablit le débit libre. Le choix est mémorisé dans le profil sous `magpie_pacing`.

Quand une course solo et la sortie Magpie sont actives, Daytona espace ses rendus avant de lire les commandes. Cela laisse du temps au traitement neuronal sur le même GPU. Après un retard important, le prochain rendu repart de l’heure courante. La simulation garde son horloge habituelle. Le plafond disparaît si le filtre devient indisponible ou si le joueur ouvre le menu. Original, Qualité, l’assistance de secours et le jeu en réseau conservent leur cadence.

Les 82 FPS sont un plafond côté jeu. Le débit affiché dépend du circuit et de la machine. Le réglage ne touche ni à la définition du jeu, ni au format HDR, ni aux ombres, ni à la correction des couleurs. Le réglage **60 %** du curseur de couleur est indépendant de l’entrée neuronale à demi-définition.

## Vérifier le HDR à la relance

Dans **Assistance → Graphismes**, actualiser le relevé pendant que le jeu tourne. Le compteur additionne la sortie HDR10 native et RTX HDR quand leur activation est confirmée. La vérification associe le journal à l’exécutable vivant et interroge NVIDIA en lecture seule pour Daytona ou sa copie locale de Magpie. Si une lecture manque, elle reste à vérifier. Une fois le jeu fermé, l’assistance affiche le choix enregistré pour le prochain lancement.

Windows transporte le signal HDR de chaque écran. Le réglage global Auto HDR ne prouve pas une conversion du jeu. Avec le HDR10 natif, éviter d’ajouter une conversion automatique ou RTX HDR. La correction de couleur native reste indépendante du compteur.

Jeu fermé, **Couper le HDR10 du jeu** sauvegarde le profil après confirmation, puis modifie uniquement la clé hdr10. Le réglage de Windows et les profils NVIDIA restent inchangés. Le commutateur de lancement --hdr10 peut demander du HDR pour une session même si le profil est en SDR. Vérifier également les arguments du raccourci si le problème persiste.
