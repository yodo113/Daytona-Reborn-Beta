# Contrôle de développement Mac 0.18 M1-R2

Cette branche de validation dispose d'un workflow dédié déclenché uniquement par un push sur mac-018-m1-r2-validation. Le workflow compile une sonde inerte sans ROM, teste le bundle natif et le supprime. Aucun export de jeu, aucun upload d'artefact, aucune exécution sur un runner payant. Le checkout source est filtré selon le manifeste de 589 fichiers et n'inclut ni audio ni ROM.

Les jobs macos-15 et macos-15-intel s'exécutent séparément. Le code de la vraie course n'est pas construit par cette sonde et nécessite une compilation locale à partir de la ROM personnelle du joueur. Aucun feu vert de diffusion avant les résultats. Voir VALIDATION.md et LISEZ-MOI.txt.
