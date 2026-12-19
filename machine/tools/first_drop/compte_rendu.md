# Première goutte sans balance : compte rendu (2026-12-19)

Analyse hors ligne des courbes du journal, aucun essai sur la machine. Script : `first_drop_analysis.py` (`py first_drop_analysis.py`,
numpy + matplotlib), sorties dans `out/` (`results.txt` = toutes les tables, `shot_N.png`, `pressure_volume.png`, `errors_*.png`).
Rédigé en français à la demande de l'utilisateur.

## Verdict court

**Sur les données disponibles, l'hypothèse n'est pas confirmée : un délai fixe depuis le départ prédit la première goutte mieux que
la stabilisation de g, que le volume net et que leur combinaison.** Mais les 7 cafés utilisables ont tous le même profil (Gagne 1/3),
la même balance et sans doute la même dose : l'horloge du profil y fait presque tout. Les données ne permettent pas de trancher
pour d'autres moutures, doses ou profils (voir « Ce qu'il faut »).

## 1. Inventaire

| Courbes | Nombre | Pression | Balance | Conditions |
|---|---|---|---|---|
| Cafés #189-193, #198, #209 | **7** | oui | oui | Gagne 1/3, pas de pré-infusion, cible 60 g ; dose et mouture non notées (#189 trop grossier, #190 plus fin d'après les notes) |
| Café #194 | 1 | oui | non (courbe de poids perdue) | Gagne 1/3 |
| Cafés #148, #149 | 2 | non | oui | Const_Flow, pré-infusion **Auto** (PuckResistance a tourné) |
| #181-187 | 7 | oui | non | panier aveugle **vidé** (réglage de la régulation, 2026-12-12) |
| #188 | 1 | oui | non | « panier plein » ; à 9 bar In = Out, donc lu ici comme panier aveugle **plein d'eau** |
| #196, 197, 203-208, 210, 211 | 10 | 0 bar | non | « tirs à blanc » sans galette ni résistance : pression nulle, inutiles ici |

Courbes : un point toutes les 0,5 s ; In, Out (ml dans l'intervalle, au 0,1 ml), pression filtrée en fin d'intervalle (0,1 bar), poids
(variation au 0,1 g), consigne, niveau de pompe ; température et chauffe depuis #195. Toutes les courbes utilisées sont dans
`machine/tools/mpc/records/` ; #181-188 et #148-149 y ont été importées le 2026-12-19 depuis `logs/journal_history.txt` (copie des
relevés du 28-11 au 14-12), avec `mpc/import_journal.py`. Le journal de la machine n'a pas été relu.

À confirmer par toi : #181-187 = panier aveugle vidé, #188 = panier aveugle plein d'eau ?

## 2. Vérité terrain

Première goutte = premier point où le poids cumulé dépasse le seuil et y reste 3 s. Le premier poids non nul vaut déjà 0,3 à 0,6 g
(la balance saute) : seuils 0,1 / 0,2 / 0,3 g donnent **exactement les mêmes instants** (0,5 g décale #192 et #209 de 0,5 s).
Instants : 18,0 à 21,0 s (médiane 18,5 s, écart-type 1,1 s). La goutte arrive toujours à la fin de la rampe de pression du profil,
à 8,3-9,3 bar.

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
(pas d'air), profil Gagne (rampe lente jusqu'à 9 bar), 3 fois ; puis 3 fois panier aveugle vidé pour comparer. Me dire lequel est lequel.
Il en ressort V(P) point par point ; la pression de l'OPV (10,6 bar) n'est pas atteinte, rien ne passe par l'OPV hors de la fuite déjà mesurée par Out.

## 4. Détecteurs

Chaque paramètre (délai, seuil) est appris sur les 6 autres cafés et testé sur le 7e (validation « leave-one-out ») : aucun ne voit
la balance. Erreur = détecté − vrai ; en ml = In − Out entre les deux instants. Variante retenue : In × 1,22, circuit élastique seul
(les autres variantes sont dans `results.txt` et ne changent pas le classement).

| Détecteur | Médiane (s) | Écart-type (s) | Pire (s) | Écart-type (ml) | Pire (ml) |
|---|---|---|---|---|---|
| Délai fixe depuis le départ | +0,5 | **1,4** | −2,5 | **1,5** | −2,1 |
| P ≥ 1 bar + délai | +0,5 | 1,5 | −2,5 | 1,5 | +2,1 |
| P ≥ 8 bar + délai | −0,5 | 2,3 | −5,0 | 2,0 | +3,1 |
| (a) g stable + délai appris | +0,5 | 2,3 | +4,5 | 3,2 | +7,5 |
| (a) g stable + 2 s (comme GaggiMate) | −3,0 | 2,1 | −5,5 | 3,4 | −8,4 |
| (b) volume net dans la galette ≥ seuil | +0,5 | 3,1 | +6,5 | 3,6 | +7,2 |
| (c) le plus tardif de (a) et (b) | +0,5 | 3,1 | +6,5 | 3,8 | +7,5 |
| (c') moyenne de (a) et (b) | +0,5 | 2,1 | +3,5 | 2,6 | +5,4 |

Capteurs bruts : même classement, (a) et (b) un peu pires (écart-type 3,5 et 4,0 s).

- **(a) g** : g chute pendant le remplissage puis se stabilise vers 12-14 s, quand la pression monte doucement vers 1,5-2 bar, soit
  5 à 8 s avant la goutte. Le détecteur repère surtout la forme du profil. Sur 48 réglages (tolérance, fenêtre, pression minimale),
  le meilleur, choisi en connaissant la vérité donc optimiste, ne fait qu'égaler le délai fixe (1,42 s). g en P (linéaire) n'est pas meilleur.
- **(b) volume** : In − Out à la goutte vaut 52 à 61 ml (écart-type 3,0 ml, 5 %), un écart relatif proche de celui du temps (6 %).
  Mais près de la goutte le débit net n'est que de ~1 ml/s : 3 ml d'écart = 3 s. **L'hypothèse « le volume est plus constant qu'un délai »
  ne tient pas ici.** #190 (mouture plus fine) a la goutte la plus tardive (20 s) avec le plus petit volume (52 ml). Le volume s'y
  trompe de +6,5 s, le temps de −1,5 s seulement.
- **(c)** : combiner ne gagne pas ; la moyenne lisse les pires cas sans battre le délai fixe.

## 5. Résolution de 0,5 s

- La vérité n'est connue qu'à 0,5 s près (écart-type ~0,15 s), plus le retard de la balance (BLE → bridge → R4) : inconnu. Son
  constant s'absorbe dans le délai appris, sa gigue non. Elle reste petite devant les erreurs mesurées (1,4 à 4 s) : ce n'est pas la grille qui limite.
- Les débits au 0,1 ml par 0,5 s font un bruit de ±0,2 ml/s sur Q (pour ~1 à 2 ml/s) : g à ±10-20 %, du même ordre que la tolérance
  de stabilité. En direct, sur 1 s d'impulsions (In 0,085 ml, Out 0,033 ml par impulsion), le bruit serait environ deux fois plus
  faible, et un seuil de volume se jugerait à l'impulsion (~0,05 s). Cela n'y changerait pas grand-chose : g se stabilise des
  secondes trop tôt et le volume varie d'un tir à l'autre. Le défaut vient du signal, pas de l'échantillonnage.

## 6. PuckResistance (pré-infusion Auto) contre la pression

- Rejoué sur les 7 cafés Gagne, il se déclenche à **10,5 s à chaque tir** : c'est la baisse de pompe du profil à 9,5 s (80 → 65 → 50 %),
  pas la galette. La pression dépasse 1 bar plus tôt (7,5 à 9 s) et ne peut monter que si la galette résiste : elle mesure ce qu'on
  veut, sans être trompée par un changement de niveau de pompe.
- Là où il a vraiment tourné (#148, #149, Const_Flow, sans courbe de pression), la goutte est venue 4,0 et 4,5 s après sa détection.
- Pour la fin de la pré-infusion, la pression est le meilleur signal, au moins en principe. **Je n'ai aucun tir avec à la fois
  pré-infusion Auto, pression et balance** pour le chiffrer.

## Ce qu'il faut pour conclure

Lecture du journal (par le bridge, comme d'habitude) : `curl http://coffee-screen.local/journal -o journal.txt` (ou l'IP du bridge si le nom ne répond pas), à faire **tous les
~10 tirs** (le journal ne garde que ~14 courbes de 30 s avec pression et poids). Envoie-moi les fichiers ; rien d'autre n'est lu.

1. **Faire varier le moment de la goutte autrement que par le profil** : même panier, balance, Gagne, 3 moutures (fine, normale,
   grossière) × 2 doses (par exemple 16 et 18 g) × 3 tirs = **18 tirs**, avec mouture et dose notées pour chaque numéro. C'est le test
   décisif : si la goutte se décale de plusieurs secondes, le délai fixe doit perdre et l'on verra si le volume suit.
2. **Un profil où la goutte tombe à basse pression** : pré-infusion longue à pression basse et plate (Bloom ou Auto), **6 tirs** avec
   balance. Là, la compliance et g auraient un rôle.
3. **Pré-infusion Auto avec pression et balance** : **5 tirs** (Ascaso ou Const_Flow en Auto) pour comparer PuckResistance et la
   pression à la goutte.
4. **Compliance** : les 3 + 3 tirs au panier aveugle décrits au §3.
5. **Capteurs à faible débit** : l'étalonnage pesé des deux capteurs à ~1-2 ml/s, déjà en attente : sans lui tout volume net
   dérive de ~20 %.

## Proposition pour FirstDrop.h (non écrite, à valider)

Logique pure comme `PuckResistance.h` (`begin(now)`, `tick(now, pressureBar, inMl, outMl)`, pas de capteur ni d'horloge à elle),
test `test/test_first_drop.cpp` sur des séquences synthétiques et sur quelques courbes réelles rejouées.

- Armée quand la pression passe `FIRST_DROP_ARM_BAR` (1 bar, comme `barloss`), puis « goutte » après `FIRST_DROP_DELAY_S`
  (délai **appris** par profil avec la balance, comme les délais d'arrêt). Sur ces données, c'est ce qui marche le mieux tout en
  restant lié à la galette (pas à l'horloge seule, qui casse si un profil change).
- Elle calcule et expose aussi, sans s'en servir pour décider, le volume net depuis l'armement et g (sur 1 s d'impulsions), pour
  les écrire dans le journal et rejouer l'analyse sur les tirs du point 1. Si ces tirs montrent que le volume suit, le critère passe
  au volume sans changer l'interface.
- À trancher avant de l'écrire : est-elle utile tout de suite, alors que le firmware compte déjà depuis 1 bar (`barloss`) ? Ou
  attend-elle les tirs ci-dessus ?
