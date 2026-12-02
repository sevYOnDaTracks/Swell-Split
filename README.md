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

## Références

Ce qui est utilisé dans le plugin :

| Quoi | Lien | À quoi ça sert ici |
|---|---|---|
| Inworld Voice Isolator (code) | https://github.com/inworld-ai/voice-isolator | réseau qui isole la voix ; source de l'export ONNX (`Prototype/export_onnx.py`) |
| Inworld Voice Isolator (poids) | https://huggingface.co/inworld/voice-isolator | poids téléchargés par le prototype Python |
| ONNX Runtime | https://github.com/microsoft/onnxruntime — https://onnxruntime.ai | exécute le modèle dans le moteur C++ |
| ONNX Runtime 1.32.0, paquet NuGet | https://www.nuget.org/api/v2/package/Microsoft.ML.OnnxRuntime/1.32.0 | binaires Windows utilisés (`ThirdParty/onnxruntime`) ; un `.nupkg` est un zip |
| JUCE | https://github.com/juce-framework/JUCE | framework du plugin (version 9.0.6) |
| Licence JUCE 9 | https://juce.com/legal/juce-9-licence/ — https://juce.com/get-juce/ | à lire avant de vendre (AGPLv3 ou licence commerciale) |

Étudié puis écarté (détails dans les rapports de phase 1) :

| Quoi | Lien | Pourquoi écarté |
|---|---|---|
| Rapidly SDK | https://github.com/rapidly-labs/rapidly-sdk — https://www.rapidly.io/docs — https://www.rapidly.io/pricing | payant après l'essai, filigrane en mode démo |
| DeepFilterNet | https://github.com/Rikorose/DeepFilterNet | débruitage seul, moins bon sur la réverbération |
| nara_wpe (WPE) | https://github.com/fgnt/nara_wpe | déréverbération classique, testée avec DeepFilterNet |
| Modèles dereverb d'anvuew | https://huggingface.co/anvuew/dereverb_mel_band_roformer | licence GPL, incompatible avec un plugin fermé |

Données de test (non distribuées, usage non commercial uniquement) :

| Quoi | Lien |
|---|---|
| DAPS (prises voix propres / pièces réelles), CC BY-NC | https://zenodo.org/records/4660670 |

Concurrent de référence : Accentize dxSplit (comparaison d'écoute non faite).
