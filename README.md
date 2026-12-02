# SWELL SPLIT

Plugin audio de Swell Audio : sépare une prise en **Voice / Reverb / Noise**.

![Interface](Documentation/interface.png)

## Comment ça marche

Le modèle est trop lourd pour le temps réel sur un processeur de portable. Le plugin fonctionne donc ainsi :

1. **Capture** (bouton rouge) pendant que le DAW joue, ou **dépose un fichier audio** sur le plugin.
2. Analyse en arrière-plan (environ 2× la durée en qualité Fast sur un Core Ultra 7 255U).
3. Réglage des trois stems (fader, mute, solo), écoute avec le bouton lecture.
4. **Glisse** la pastille `⠿ ↗` (sur la forme d'onde = mixage réglé, à côté d'une icône = ce stem seul) vers une piste du DAW, ou bouton d'export.

Roue de réglages : couleur d'accent, taille de la fenêtre, qualité (Fast / Best). La fenêtre se redimensionne aussi par le coin.

## État

- Windows : VST3 et Standalone compilés, vérifiés par un test sans DAW (`Plugin/Tests/HostSimulation.cpp`).
- **Jamais testé dans un vrai DAW**, gestes souris (glisser-déposer, menu) non vérifiés.
- **macOS / AU : code préparé mais jamais compilé** → [Documentation/MAC.md](Documentation/MAC.md).

Détails, mesures, compilation Windows, limites : [Documentation/PHASE2_PLUGIN.md](Documentation/PHASE2_PLUGIN.md).
Historique : [PHASE1_RAPIDLY_ANALYSIS.md](Documentation/PHASE1_RAPIDLY_ANALYSIS.md) (SDK Rapidly, abandonné), [PHASE1B_OPEN_SOURCE_ENGINE.md](Documentation/PHASE1B_OPEN_SOURCE_ENGINE.md).

## Arborescence

```
Engine/         moteur C++ (interface SeparationEngine, modèle ONNX, outil en ligne de commande)
Engine/models/  voice_isolator_offline_int8.onnx (67 Mo, dans le dépôt)
Plugin/         plugin JUCE (Source/, Resources/, Tests/)
Prototype/      prototype Python et export ONNX du modèle
Benchmarks/     mesures de vitesse et de qualité
Documentation/  rapports
ThirdParty/     JUCE et ONNX Runtime (non versionnés, voir la documentation)
```

## Licences des composants

| Composant | Licence |
|---|---|
| Modèle `voice_isolator_offline*.onnx` : dérivé d'Inworld Voice Isolator v1 (export ONNX, version 8 bits quantifiée) | Apache-2.0 |
| ONNX Runtime | MIT |
| JUCE 9 | AGPLv3 ou licence commerciale JUCE (à régler avant de vendre) |
