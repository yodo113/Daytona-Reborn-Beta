# Relais Internet de Daytona Reborn

Pour jouer en réseau avec des amis hors de chez soi, même quand la box n'ouvre pas de port
(pas d'UPnP) : chaque jeu se connecte **vers** le relais (WebSocket sur HTTPS), rien à régler sur la box.

- `src/index.js` : le relais (Cloudflare Worker + un Durable Object par partie, nommé d'après le code de partie).
- `wrangler.toml` : la configuration (offre gratuite : Durable Objects « SQLite »).
- Côté jeu : `src/app/relay_bridge.cpp` ; essayé en dernier, après le réseau local, l'adresse publique et le port ouvert.

## En ligne depuis le 10/12/2026

Adresse : `https://daytona-relais.daytona-relais.workers.dev` (compte Cloudflare gratuit de Mel), **réglée par défaut dans le jeu**
(`relay_url` du profil ; champ vide dans Réglages > Multijoueur : pas de relais). Tous les joueurs gardent la même.

Essai sur le vrai relais : `test_relay 1 https://daytona-relais.daytona-relais.workers.dev` (troisième argument : secondes
d'attente au salon ; 150 s essayées, liaison tenue).

Pour mettre à jour le relais (Node portable dans `outils\node`, à ajouter au PATH de la commande) :
```
cd relais
npx wrangler login --scopes account:read user:read workers_scripts:write      (Mel autorise dans son navigateur)
npx wrangler deploy
```

Essai local sans compte : `npx wrangler dev --port 8787 --ip 127.0.0.1`, puis `test_relay 1 http://127.0.0.1:8787` (fait le 10/12 : OK), ou dans le jeu l'adresse `http://127.0.0.1:8787`.

## Consommation (offre gratuite)

Limites du jour (remise à zéro à 00:00 UTC, soit 1 h à Paris l'hiver) : 100 000 requêtes et 13 000 Go-s.
Chaque message reçu par le relais compte pour 1/20 de requête ; les messages envoyés sont gratuits.
Le jeu regroupe ce qu'il envoie : environ **60 messages par seconde et par joueur** (mesuré : 182/s pour 3 bornes).

| Partie | Messages reçus / heure | Requêtes / heure | Durée par jour avant la limite |
|---|---|---|---|
| 2 joueurs | ~430 000 | ~21 600 | ~4 h 30 |
| 8 joueurs | ~1 730 000 | ~86 400 | ~1 h 10 |

Durée de calcul : une partie occupe ~450 Go-s par heure (~28 h de parties par jour avant la limite), donc ce sont
les requêtes qui limitent. Une partie au salon sans course ne coûte presque rien (l'objet se met en veille).

À vérifier après la mise en ligne, dans le tableau de bord Cloudflare : la documentation applique la règle du 1/20
à la facturation, sans dire clairement si elle s'applique aussi au quota gratuit du jour. Sinon, une partie à deux
tiendrait ~15 minutes par jour : il faudrait alors regrouper davantage (au prix d'un peu de retard) ou passer à l'offre
payante (5 $/mois).

Quand la limite du jour est atteinte, le relais refuse les connexions jusqu'au lendemain ; le jeu en réseau local
et par port ouvert continue de marcher.

### Regrouper les trames (réglage `relay_frames`, 1 à 4)

Dans le profil (`relay_frames=`), tous les joueurs pareil. Mesuré avec 3 bornes : 180, 96, 64, 48 messages par seconde
pour 1, 2, 3, 4 trames par message. Retard ajouté : environ 17 ms par trame en plus, à chaque passage par le relais
(un invité vers l'hôte ; d'un invité à l'autre, le jeu de l'hôte fait passer deux fois).

| Partie à 2, par jour | 1 trame | 2 | 3 | 4 |
|---|---|---|---|---|
| si la règle du 1/20 vaut pour le quota gratuit | ~4 h 30 | ~9 h | ~14 h | ~18 h |
| si chaque message compte | ~14 min | ~28 min | ~42 min | ~55 min |
| retard ajouté par passage | 0 | +17 ms | +34 ms | +51 ms |

La documentation officielle (tarifs Durable Objects, note 2) ne tranche pas : la règle du 1/20 y est écrite pour la
facturation des requêtes, sans mention de l'offre gratuite. À mesurer dans le tableau de bord après une vraie partie.

## Invitations depuis le navigateur

Le relais donne à l’hôte un lien HTTPS propre à sa session. La page indique si la course accepte des joueurs. Son bouton ouvre le lanceur installé sous Windows. Le lien peut être partagé dans une conversation Discord ou WhatsApp.

Pour activer les annonces du salon communautaire sur ce relais, configurer la variable `DISCORD_CHANNEL_URL` avec le lien du salon Discord et le secret Worker `DISCORD_WEBHOOK_URL` avec le webhook entrant de ce même salon. La liaison `DISCORD_LIMIT` limite les annonces. Le webhook reste côté serveur. Une annonce part uniquement sur demande de l’hôte, une fois par session. Sans configuration Discord, le lien de course reste disponible.

Les deux joueurs doivent utiliser la version avec confirmation de départ (protocole 3). Le bouton de départ est disponible une fois tous les pilotes prêts. Changer de circuit ou de formule, ou revenir au salon après la course, efface les confirmations.
