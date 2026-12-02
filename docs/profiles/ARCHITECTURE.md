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
VolumeSource (interface) "combien dans la tasse ?", "la cible est-elle atteinte ?", "délai d'arrêt"
   ├── FlowEstimateVolume   In - Out - perte, OutEstimate, StopDelay appris   (aujourd'hui, sans balance)
   └── ScaleVolume          poids de la balance Bluetooth, brewDelay appris   (plus tard)
```

Le choix de la source se fait au démarrage d'une extraction : `ScaleVolume` si une balance est connectée,
sinon `FlowEstimateVolume`. Le profil ne change pas : sa cible `volumetric` s'applique à la source choisie.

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
et `FlowEstimateVolume` n'apprend pas son délai, comme le fait `ExtractionController::finish()` aujourd'hui.

## Ce qui reste hors format

- Le rinçage : traité autrement, hors de ce profil.
- La perte (`loss`) et la correction CAL : propres à `FlowEstimateVolume`.
- Le délai d'arrêt et son apprentissage : propres à chaque source.

## Ordre de migration (un commit par étape, sur la branche `gaggimate-format`)

1. Interfaces `VolumeSource` (fait : `src/coffee/VolumeSource.h`) et table de phases en C++ (pas encore).
2. `FlowEstimateVolume` : enveloppe le code actuel de `ExtractionController` (volume, `StopDelay`, `OutEstimate`),
   sans changer le comportement. Les tests existants doivent passer tels quels.
3. `ShotSequencer` : lit la table de phases et remplace la logique de phases de `ExtractionController`.
4. `ScaleVolume` et le choix automatique au démarrage.

Chaque étape se vérifie avec `./test/run.sh` et `./tools/check_flash.sh`. Aucune extraction n'est lancée
sur la machine sans l'accord de l'utilisateur.
