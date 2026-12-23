# Première goutte sans balance : compte rendu (2026-12-19)

Analyse hors ligne des courbes du journal, aucun essai sur la machine. Script : `first_drop_analysis.py` (`py first_drop_analysis.py`,
numpy + matplotlib), sorties dans `out/` (`results.txt` = toutes les tables, `shot_N.png`, `pressure_volume.png`, `errors_*.png`).
Rédigé en français à la demande de l'utilisateur.

## Verdict court

**Sur les 11 cafés disponibles, l'hypothèse n'est pas confirmée : le passage de la pression à 1 bar suivi d'un délai appris
(écart-type 1,7 s, 1,5 ml) et même un délai fixe depuis le départ (1,9 s) prédisent la première goutte bien mieux que la
stabilisation de g (5,8 s), que le volume net (6,2 s) et que leur combinaison.** Les 11 cafés ont tous le même profil (Adaptive) ;
dose et mouture ne sont pas notées. Le volume net est en plus faussé sur #223-226 par un comportement nouveau du capteur Out (§7).

**Mise à jour du 2026-12-19 (demandée par l'utilisateur) :** `FirstDrop.h` est codé (§8). Il ne remplace pas le comptage depuis 1 bar,
il le corrige : la goutte = 1 bar + délai appris, et l'eau pompée entre 1 bar et la goutte, comparée à sa valeur habituelle, corrige la
tasse. Sur les 7 cafés où Out est sain, l'erreur sur le poids final passe de 2,4 à 1,8 g d'écart-type (pire 4,1 → 2,6 g), autant que
si la vraie goutte était connue. Compter un **volume** depuis 1 bar (ce que fait `barloss`) place la goutte à ±6-7 ml ; le **délai**
la place à ±1,5 ml.

## 1. Inventaire

| Courbes | Nombre | Pression | Balance | Conditions |
|---|---|---|---|---|
| Cafés #189-193, #198, #209 | **7** | oui | oui | Adaptive, pas de pré-infusion, cible 60 g ; dose et mouture non notées (#189 trop grossier, #190 plus fin d'après les notes) ; 2026-12-12 à 12-14 |
| Cafés #223-226 | **4** | oui | oui | Adaptive, cible 60 g, entre le 14 et le 19-12 ; dose et mouture non notées. Lus sur la machine le 2026-12-19 |
| Café #194 | 1 | oui | non (courbe de poids perdue) | Adaptive |
| Cafés #148, #149 | 2 | non | oui | Const_Flow, pré-infusion **Auto** (PuckResistance a tourné) |
| #181-187 | 7 | oui | non | panier aveugle **vidé** (réglage de la régulation, 2026-12-12) |
| #188 | 1 | oui | non | « panier plein » ; à 9 bar In = Out, donc lu ici comme panier aveugle **plein d'eau** |
| #196, 197, 203-208, 210, 211 | 10 | 0 bar | non | « tirs à blanc » sans galette ni résistance : pression nulle, inutiles ici |

Courbes : un point toutes les 0,5 s ; In, Out (ml dans l'intervalle, au 0,1 ml), pression filtrée en fin d'intervalle (0,1 bar), poids
(variation au 0,1 g), consigne, niveau de pompe ; température et chauffe depuis #195. Toutes les courbes utilisées sont dans
`machine/tools/mpc/records/`, importées avec `mpc/import_journal.py` : #181-188 et #148-149 depuis `logs/journal_history.txt` (copie
des relevés du 28-11 au 14-12), #223-226 depuis le journal lu par le bridge le 2026-12-19 (`logs/journal_2026-12-19.txt`, non versionné).
#215-222 de ce journal : surpressions en MANUAL et arrêts à froid, sans courbe utile.

L'état du panier de #181-188 (vidé ou plein d'eau) n'est pas connu (l'utilisateur ne s'en souvient pas, 2026-12-19) : il est
déduit des notes du 12-12 et du palier In = Out. Cela ne touche que l'estimation de C (§3), pas les détecteurs.

## 2. Vérité terrain

Première goutte = premier point où le poids cumulé dépasse le seuil et y reste 3 s. Le premier poids non nul vaut déjà 0,3 à 0,6 g
(la balance saute) : seuils 0,1 / 0,2 / 0,3 g donnent **exactement les mêmes instants** (0,5 g décale certains tirs de 0,5 s).
Instants : 15,0 à 21,0 s (médiane 18,5 s, écart-type 1,8 s). La goutte arrive toujours vers la fin de la rampe de pression du profil,
à 8,0-9,3 bar.

## 3. Compliance C

- Les capteurs ne s'accordent pas : au palier de 9 bar du panier aveugle (rien ne passe), Out / In = **1,22** à ~1 ml/s. Soit In
  sous-compte aux faibles débits, soit Out sur-compte. Cohérent avec l'écart déjà vu (poids 13-35 % plus rapide que In - Out en fin
  de tir). Le script teste les deux : capteurs bruts et In × 1,22.
- Panier aveugle vidé (#181-187) : modèle V(P) = a·P + V0·P/(1+P) (partie élastique + air comprimé). Partie élastique a ≈ 0 à
  0,1 ml/bar (≤ 1 ml jusqu'à 9 bar) ; « V0 » = 25 à 65 ml selon le tir : c'est l'air du panier vidé, pas le circuit. Il n'existe pas
  avec une galette (petit volume au-dessus, air chassé à travers la galette sèche).
- #188 (plein d'eau ?) : 6 à 8 ml de 1,4 à 8,9 bar, soit 0,8 à 1,1 ml/bar en moyenne, plus raide à basse pression : il restait de l'air.
- **Conséquence : pour ces cafés C ne change rien**, car la goutte tombe toujours vers 9 bar. Le volume stocké est alors le même à
  chaque tir et s'annule dans un seuil appris. C ne compterait que si la goutte tombait à des pressions différentes (autre profil).

**Mesure proposée pour C (à faire avec toi, pompe en marche, chauffe inutile)** : panier aveugle **rempli d'eau à ras** avant de verrouiller
(pas d'air), profil Adaptive (rampe lente jusqu'à 9 bar), 3 fois ; puis 3 fois panier aveugle vidé pour comparer. Me dire lequel est lequel.
Il en ressort V(P) point par point ; la pression de l'OPV (10,6 bar) n'est pas atteinte, rien ne passe par l'OPV hors de la fuite déjà mesurée par Out.

## 4. Détecteurs

Chaque paramètre (délai, seuil) est appris sur les 10 autres cafés et testé sur le 11e (validation « leave-one-out ») : aucun ne
voit la balance. Erreur = détecté − vrai ; en ml = In − Out entre les deux instants. Variante : In × 1,22, circuit élastique seul
(les autres variantes sont dans `results.txt` et ne changent pas le classement).

| Détecteur | Médiane (s) | Écart-type (s) | Pire (s) | Écart-type (ml) | Sans #224-226, écart-type (s) |
|---|---|---|---|---|---|
| Délai fixe depuis le départ | −0,3 | 1,9 | +3,5 | 1,7 | 1,8 |
| **P ≥ 1 bar + délai** | −0,3 | **1,7** | −2,8 | **1,5** | **1,6** |
| P ≥ 1 bar + volume depuis (comme `barloss`) | 0,0 | 5,8 | +15,5 | 6,7 | – |
| P ≥ 8 bar + délai | −0,5 | 2,0 | −5,0 | 1,6 | – |
| (a) g stable + délai appris | −1,5 | 5,8 | +12,3 | 7,6 | 4,8 |
| (a) g stable + 2 s (comme GaggiMate) | −2,5 | 4,9 | +9,5 | 6,1 | 4,6 |
| (b) volume net dans la galette ≥ seuil | 0,0 | 6,2 | +13,5 | 7,7 | 4,0 |
| (c) le plus tardif de (a) et (b) | +3,8 | 6,4 | +13,5 | 8,3 | – |
| (c') moyenne de (a) et (b) | +0,4 | 5,7 | +11,1 | 7,1 | 4,1 |

(Dernière colonne : capteurs bruts, `out/results_without_224-226.txt`.) Sur les 7 premiers cafés seuls, le délai fixe était premier
(1,4 s) et P ≥ 1 bar second (1,5 s) : avec 11 tirs, l'ordre s'inverse de peu, l'écart n'est pas significatif.

- **(a) g** : g chute pendant le remplissage puis se stabilise vers 12-14 s, quand la pression monte doucement vers 1,5-2 bar, soit
  plusieurs secondes avant la goutte. Le détecteur repère surtout la forme du profil. Sur 48 réglages (tolérance, fenêtre, pression
  minimale), le meilleur, choisi en connaissant la vérité donc optimiste, atteint 2,1 s (médiane des réglages : 5,3 s) : toujours
  moins bon que la pression. g en P (linéaire) n'est pas meilleur.
- **(b) volume** : In − Out à la goutte vaut 52 à 61 ml sur #189-209, mais 46-53 ml sur #223-226. Près de la goutte le débit net
  n'est que de ~1 ml/s : 3 ml d'écart = 3 s. **L'hypothèse « le volume est plus constant qu'un délai » ne tient pas ici.** #190
  (mouture plus fine) : goutte tardive (20 s) avec un petit volume (52 ml) ; #223 : goutte précoce (15 s), volume moyen (53 ml).
- **Capteur Out sur #224-226 (nouveau ; #223 aussi, cause probable au §7)** : Out compte 0,1-0,3 ml par 0,5 s dès 1,5 s, à 0,1 bar, alors que l'OPV ne s'ouvre qu'à
  10,6 bar ; puis il débite 0,5-1,3 ml par 0,5 s dès 2-4 bar (0,2-0,4 avant), et sur #225 il dépasse In à 9 bar pendant que le
  café coule, ce qui est impossible. Out total : 42-58 ml contre 22-43 avant. Cause à chercher (OPV qui fuit à basse pression,
  vapeur ou bulles dans le retour, parasite sur A2 ?) : tant qu'elle n'est pas comprise, **tout volume net est suspect**. Les
  détecteurs à pression ne sont pas touchés.
- **(c)** : combiner ne gagne pas.

## 5. Résolution de 0,5 s

- La vérité n'est connue qu'à 0,5 s près (écart-type ~0,15 s), plus le retard de la balance (BLE → bridge → R4) : inconnu. Son
  constant s'absorbe dans le délai appris, sa gigue non. Elle reste petite devant les erreurs mesurées (1,4 à 4 s) : ce n'est pas la grille qui limite.
- Les débits au 0,1 ml par 0,5 s font un bruit de ±0,2 ml/s sur Q (pour ~1 à 2 ml/s) : g à ±10-20 %, du même ordre que la tolérance
  de stabilité. En direct, sur 1 s d'impulsions (In 0,085 ml, Out 0,033 ml par impulsion), le bruit serait environ deux fois plus
  faible, et un seuil de volume se jugerait à l'impulsion (~0,05 s). Cela n'y changerait pas grand-chose : g se stabilise des
  secondes trop tôt et le volume varie d'un tir à l'autre. Le défaut vient du signal, pas de l'échantillonnage.

## 6. PuckResistance (pré-infusion Auto) contre la pression

- Rejoué sur les 11 cafés Adaptive, il se déclenche à **10,0-10,5 s à chaque tir** : c'est la baisse de pompe du profil à 9,5 s (80 → 65 → 50 %),
  pas la galette. La pression dépasse 1 bar plus tôt (7,5 à 9,5 s) et ne peut monter que si la galette résiste : elle mesure ce qu'on
  veut, sans être trompée par un changement de niveau de pompe.
- Là où il a vraiment tourné (#148, #149, Const_Flow, sans courbe de pression), la goutte est venue 4,0 et 4,5 s après sa détection.
- Pour la fin de la pré-infusion, la pression est le meilleur signal, au moins en principe. **Je n'ai aucun tir avec à la fois
  pré-infusion Auto, pression et balance** pour le chiffrer.

## 7. Le capteur Out depuis #223 : cause probable

Ce que montrent les courbes (`machine/tools/mpc/records/`) :

- **Pompe arrêtée, Out ne compte rien** (après l'arrêt de #223-226 : 0,4 à 3 ml en 40 s, comme avant). Ce n'est donc pas un parasite
  électrique permanent sur A2.
- **Pompe en marche, Out compte dès 0,1 bar** (#224 : 0,25 ml/s, #225 : 0,36 ml/s ; 0,00 sur les 26 tirs d'avant, panier aveugle
  compris). Entre 2 et 8 bar il compte 0,9 à 1,3 ml/s, contre 0,5 à 0,8 ml/s avant, et à 9 bar il **dépasse In** sur #225 et #226,
  ce qui est impossible pour de l'eau, puisque Out est une branche de In. Le défaut touche les 4 tirs #223-226, pas seulement
  #224-226 : #223 a 57 ml d'Out.
- Entre #214 (14-12) et #223, le journal montre **#215-218 : des surpressions à froid (17-18 °C) en MANUAL et même au repos, avec
  In = 0,0 ml** sur 12 s, puis #219-222 : des arrêts courts à 18 °C. La pompe a donc tourné sans que l'eau passe : réservoir vide,
  désamorçage ou circuit ouvert. Quelque chose a changé dans l'hydraulique ce jour-là.
- Aucune modification du firmware entre le 14 et le 19-12 ne touche les impulsions des débitmètres. Il y a eu la restructuration de
  la pompe (`PumpController`) et la chauffe LQG (appelée MPC à l'époque), mais rien sur A2 ni sur les interruptions.

**Hypothèse la plus probable : de l'air dans la branche de l'OPV, depuis le passage à sec du 15-18.** Le Digmesa est dans un cul-de-sac
fermé par l'OPV. À chaque coup de la pompe vibrante (50 Hz), l'eau y va et vient. Avec de l'air dans la branche, ce va-et-vient
grandit. Une turbine à un seul capteur ne sait pas dans quel sens elle tourne, donc elle peut compter les deux sens. Cela explique tout :
des impulsions pompe en marche seulement, dès 0,1 bar, plus nombreuses quand la pompe pousse fort, et un Out plus grand que In.
**Autre possibilité : l'OPV fuit** (une saleté sur le siège après les surpressions). Elle explique les débits entre 2 et 8 bar, mais
pas Out > In.

**Comment trancher (avec toi, sans chauffe) :**
1. Regarder la sortie de l'OPV vers le réservoir pendant un tir ou un `c opv` arrêté vers 5 bar. Si de l'eau coule sous 10 bar, l'OPV
   fuit. Si rien ne coule alors que Out compte, c'est l'air ou le va-et-vient.
2. Purger la branche : `c opv`, qui ouvre l'OPV en grand quelques secondes, 2 ou 3 fois, puis un café pesé. Si Out redevient comme
   avant (0 sous 1 bar, < 0,8 ml/s entre 2 et 8 bar), c'était de l'air.
3. Si ça revient, un clapet anti-retour juste avant le Digmesa supprime le va-et-vient.

Tant que ce n'est pas réglé, **tout volume net est faux de 20 à 40 ml** sur ces tirs, `barloss` comme `FirstDrop`. Sur les 11 tirs, le
poids final est prédit à ±16 g. Les détecteurs à pression ne sont pas touchés.

## 8. FirstDrop.h, codé (2026-12-19)

- `machine/src/core/volume/FirstDrop.h`, en logique pure, testé par `test/test_first_drop.cpp` : la classe seule, la règle sur les vrais
  profils, des extractions simulées et la place dans l'EEPROM. `tools/check.sh` passe en entier (RAM 21,1 Ko). **Rien n'est flashé.**
- **Quels profils** : c'est déduit des phases, sans liste de profils ni champ JSON (`ShotProfile::countsFirstDrop()`). Il faut une cible
  de volume dans la tasse (Manual et Time n'en ont pas) et la pompe en marche dans **toutes** les phases. Un trempage pompe arrêtée
  (l'attente du menu, Bloom) fait tomber la goutte quand la galette s'égoutte, et un délai après 1 bar n'en dit rien. Résultat : Adaptive
  oui, Bloom non, Ascaso et Const Flow seulement **sans attente** (`wait 0`), avec ou sans pré-infusion, Auto compris. Le capteur de
  pression est aussi nécessaire.
- **Effet** : le comptage depuis 1 bar (`barloss`) reste. À la goutte trouvée (1 bar + délai), la tasse gagne le volume habituel moins
  le volume de ce café entre 1 bar et la goutte, borné à ±10 ml. Le chiffre de la tasse peut donc bouger de quelques ml à ce moment-là.
- **Apprentissage** par profil. La balance donne la vraie goutte : poids > 0,3 g pendant 3 s. La première fois, son délai après 1 bar
  et le volume de l'intervalle sont pris tels quels ; ensuite 30 % de l'écart. Un poids saisi dans CAL corrige seulement le volume
  habituel. **Tant qu'aucun café pesé n'a été fait avec ce profil, rien ne change.** Deux octets par profil, dans les places libres de
  l'EEPROM.
- Pas encore visible sur le téléphone ni dans le journal. Je l'ajoute si tu veux le suivre (`s` : délai et volume appris).
- À essayer sur la machine **après avoir réglé le capteur Out (§7)** : avec Out faux, le volume de l'intervalle l'est aussi et la
  correction serait au mieux du bruit (bornée à ±10 ml).

## Ce qu'il faut pour conclure

Lecture du journal (par le bridge, comme d'habitude) : `curl http://coffee-screen.local/journal -o journal.txt` (ou l'IP du bridge si le nom ne répond pas), à faire **tous les
~10 tirs** (le journal ne garde que ~14 courbes de 30 s avec pression et poids). Envoie-moi les fichiers ; rien d'autre n'est lu.

1. **Faire varier le moment de la goutte autrement que par le profil** : même panier, balance, Adaptive, 3 moutures (fine, normale,
   grossière) × 2 doses (par exemple 16 et 18 g) × 3 tirs = **18 tirs**, avec mouture et dose notées pour chaque numéro. C'est le test
   décisif : si la goutte se décale de plusieurs secondes, le délai fixe doit perdre et l'on verra si le volume suit.
2. **Un profil où la goutte tombe à basse pression** : pré-infusion longue à pression basse et plate (Bloom ou Auto), **6 tirs** avec
   balance. Là, la compliance et g auraient un rôle.
3. **Pré-infusion Auto avec pression et balance** : **5 tirs** (Ascaso ou Const_Flow en Auto) pour comparer PuckResistance et la
   pression à la goutte.
4. **Compliance** : les 3 + 3 tirs au panier aveugle décrits au §3.
5. **Le capteur Out de #223-226** (à faire EN PREMIER) : les essais du §7, avant tout tir où le volume compte.
6. **Capteurs à faible débit** : l'étalonnage pesé des deux capteurs à ~1-2 ml/s, déjà en attente : sans lui tout volume net
   dérive de ~20 %.

