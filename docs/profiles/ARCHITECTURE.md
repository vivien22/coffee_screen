# Architecture cible : profils, séquenceur et source de volume

Statut : **proposition**, pas encore codée. Les fichiers `current_auto.json` et `current_auto_flowlimit.json`
décrivent le comportement actuel dans le format GaggiMate, sans rinçage.

## Couches

```
Profile (données)        phases décrites comme dans GaggiMate (JSON -> table constexpr sur le R4)
   │
ShotSequencer            machine d'état : pré-infusion, attente, extraction. Lit la table, ne connaît pas les capteurs
   │            │
   │            └──> PumpOutput    niveau du dimmer (ou consigne de débit via FlowLimit), SSR, vanne
   │
Volume (interface) "combien dans la tasse ?", "la cible est-elle atteinte ?", "délai d'arrêt"
   ├── FlowVolume   In - Out - perte, OutEstimate, StopDelay appris   (aujourd'hui, sans balance)
   └── ScaleVolume          poids de la balance Bluetooth, brewDelay appris   (plus tard)
```

Le choix de la source n'est pas figé au démarrage. Les deux sources tournent en parallèle pendant toute
l'extraction, et la machine ne fait que choisir laquelle sert à la cible :

- **Hors extraction** : à chaque passage, la source active suit la présence de la balance. Balance connectée
  et saine : `ScaleVolume`. Sinon : `FlowVolume`. Une connexion ou une déconnexion au repos prend effet tout de suite.
- **Pendant une extraction** : la source ne change pas, pour que la cible reste comparée à une même mesure.
  - Déconnexion de la balance en cours de tirage : bascule immédiate sur `FlowVolume`. Comme les deux sources
    ont compté depuis le départ, la bascule ne saute pas de volume. Un avertissement est affiché.
  - Connexion de la balance en cours de tirage : ignorée jusqu'à la prochaine extraction (la tare et le point
    de départ du poids ne sont pas connus).

Le profil ne change pas : sa cible `volumetric` s'applique à la source active.

## Délai d'arrêt : l'analogie GaggiMate

GaggiMate n'a pas de « stop delay » nommé, mais il a le même mécanisme :

- `brewDelay` (réglage, ms) : la quantité d'eau prévue après l'arrêt vaut `débit × brewDelay`, bornée entre 0 et 8 ml
  (`BrewProcess::progress`, `predictedAddedVolume`).
- Après chaque extraction, `VolumetricRateCalculator::getOvershootAdjustMillis` compare le volume réel au volume
  attendu et corrige `brewDelay` (`Controller.cpp`, `getNewDelayTime`), puis le sauvegarde.

Notre `StopDelay` fait la même chose, en secondes et à partir du débit d'entrée In après l'arrêt, avec un gain de 0,30.
La différence importante : chaque source apprend son propre délai. Avec une balance, l'erreur se mesure sur le poids ;
sans balance, sur In. Un seul délai partagé mélangerait les deux. Le délai reste donc **dans la source**, pas dans le séquenceur.

## Limite de débit (flowLimit)

Dans le format, c'est `pump: {target: "flow", flow: <limite>, pressure: 0}` sur la phase d'extraction
(voir `current_auto_flowlimit.json`). Le séquenceur ne règle pas la pompe lui-même : il donne le niveau
calculé par `FlowLimit` à `PumpOutput`. Quand la limite s'applique, il prévient la source (`flowLimited = true`),
et `FlowVolume` n'apprend pas son délai, comme le fait `ExtractionController::finish()` aujourd'hui.

## Ce qui reste hors format

- Le rinçage : traité autrement, hors de ce profil.
- La perte (`loss`) et la correction CAL : propres à `FlowVolume`.
- Le délai d'arrêt et son apprentissage : propres à chaque source.

## Ordre de migration (un commit par étape, sur la branche `gaggimate-format`)

1. Interface `Volume` (`src/coffee/Volume.h`). **Fait.**
2. `FlowVolume` (`src/coffee/FlowVolume.{h,cpp}`) : reprend de `ExtractionController` le volume (In - Out - perte),
   `OutEstimate` et `StopDelay`. `ExtractionController` ne parle plus qu'à `Volume`, son interface publique est inchangée.
   **Fait** : `./test/run.sh` donne exactement les mêmes sorties qu'avant.
3. Table de phases en C++ (structures de `profile.h` de GaggiMate) et `ShotSequencer` qui la lit à la place de la table
   `PHASES[]` actuelle.
4. `ScaleVolume`, la sélection dynamique et la calibration de `FlowVolume` par la balance : **pas avant d'avoir la
   balance** (le Nano R4 n'a pas de connexion). Rien n'est créé pour l'instant : `ExtractionController` tient un
   `Volume *` qui pointe sur `FlowVolume`, c'est le seul point à changer.

Chaque étape se vérifie avec `./test/run.sh` et `./tools/check_flash.sh`. Aucune extraction n'est lancée
sur la machine sans l'accord de l'utilisateur.
