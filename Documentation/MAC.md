# Reprendre le projet sur Mac

> **Rien de ce qui suit n'a été compilé ni testé sur macOS.** Le code a été rendu portable
> depuis Windows (pas de Mac disponible). Attends-toi à quelques erreurs de compilation à corriger.

## Ce qu'il faut installer

- Xcode (ou les Command Line Tools) et CMake ≥ 3.22 (`brew install cmake`).
- Optionnel : `brew install libomp` pour OpenMP (plus de cœurs utilisés). Sans lui, ça compile quand même.

## Ce qui n'est pas dans le dépôt (à remettre dans `ThirdParty/`)

1. **JUCE 9.0.6**

   ```bash
   git clone --depth 1 --branch 9.0.6 https://github.com/juce-framework/JUCE.git ThirdParty/JUCE
   ```

2. **ONNX Runtime 1.32.0 pour macOS** (licence MIT), à ranger ainsi :

   ```
   ThirdParty/onnxruntime/include/   les en-têtes (onnxruntime_cxx_api.h, …)
   ThirdParty/onnxruntime/lib/       libonnxruntime*.dylib
   ```

   Sur Windows, je l'ai pris dans le paquet NuGet `Microsoft.ML.OnnxRuntime` 1.32.0
   (un `.nupkg` est un zip : en-têtes dans `build/native/include`, binaires dans `runtimes/<plateforme>/native`).
   **Non vérifié** : que ce paquet contient bien `runtimes/osx-arm64/native/libonnxruntime.dylib`.
   Sinon, l'archive `onnxruntime-osx-*.tgz` des releases GitHub de `microsoft/onnxruntime`
   (inaccessibles depuis mon PC, donc non vérifiées non plus).

## Le modèle

- `Engine/models/voice_isolator_offline_int8.onnx` (67 Mo, qualité « Fast ») **est dans le dépôt**.
- Le modèle 32 bits (257 Mo, qualité « Best ») dépasse la limite GitHub : il se régénère avec
  `Prototype/export_onnx.py` (voir PHASE2_PLUGIN.md) ou se copie depuis le PC. Sans lui, « Best »
  affichera « model file not found » ; « Fast » marche.

## Compiler

```bash
cmake -S Plugin -B Plugin/build -G Xcode
cmake --build Plugin/build --config Release --target SwellSplit_VST3 SwellSplit_AU SwellSplit_Standalone SwellSplit_HostSimulation
```

Résultat attendu dans `Plugin/build/SwellSplit_artefacts/Release/` (VST3, AU, Standalone).
Le CMake copie le modèle dans `Contents/Resources` et la dylib dans `Contents/MacOS` (rpath `@loader_path`).

Test sans DAW (comme sur Windows) :

```bash
Plugin/build/SwellSplit_HostSimulation_artefacts/Release/SwellSplit_HostSimulation <prise.wav> <dossier_sortie>
```

## Points à surveiller sur Mac

| Point | État |
|---|---|
| Noyau de scan (`Engine/native/swell_scan.c`) | Boucle C simple hors MSVC (plus d'AVX2/SVML). Vitesse sur Apple Silicon **non mesurée**. |
| OpenMP | Facultatif. Sans `libomp`, le noyau et le découpage tournent sur un seul cœur. |
| Chargement de `libonnxruntime.dylib` | rpath `@loader_path` : **non testé**. Si le plugin ne charge pas : `otool -L` sur le binaire, puis `install_name_tool`. |
| Signature / notarisation | Rien de fait. Logic refuse un AU non signé ; en local : `codesign --force --deep -s - "Swell Split.component"`. |
| Glisser-déposer vers le DAW | Jamais testé à la souris, ni sur Windows ni sur Mac. |
| Accélération CoreML / GPU | Non branchée (ONNX Runtime CPU seulement). Piste pour se rapprocher du temps réel. |
