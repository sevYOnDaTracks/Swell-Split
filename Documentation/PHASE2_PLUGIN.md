# Phase 2 — Moteur C++ et plugin (état au 2026-12-02)

Machine de mesure : Windows 11 x64, Intel Core Ultra 7 255U (12 cœurs, pas de carte graphique dédiée). Tous les chiffres sont mesurés.

## 1. Vitesse du modèle

Le modèle retenu (Inworld Voice Isolator, 64 M de paramètres, Apache-2.0) demande environ 225 milliards de multiplications par seconde d'audio. C'est ce volume qui fixe la vitesse, pas la latence.

| Configuration | Vitesse (1 = temps réel) | Qualité (SI-SDR voix, fixture 12 s) |
|---|---|---|
| PyTorch 2.2, code d'origine | 0,18× | 11,1 dB |
| PyTorch + scan Mamba réécrit en C (`Engine/native/swell_scan.c`) | 0,36× | identique (écart −134 dB) |
| ONNX Runtime 1.32 + scan C, 32 bits flottants | 0,43–0,49× par fenêtre | 11,12 dB, STOI 0,963 |
| ONNX Runtime, poids quantifiés 8 bits (« Fast ») | non mesuré par fenêtre | 10,84 dB, STOI 0,960 |

Sur un fichier long, les fenêtres de 8 s se recouvrent de 2 s : la vitesse de bout en bout mesurée sur 12 s est **0,32× (Best) et 0,50× (Fast)**. Une prise de 3 minutes mono demande donc environ 6 minutes (Fast) ou 9 minutes (Best) sur ce PC ; le double en stéréo.

- La moitié du temps d'origine partait dans une boucle Python (le « scan » des couches Mamba). Elle est maintenant en C (AVX2 + OpenMP).
- Ce qui reste est du produit de matrices, déjà proche de ce que ce processeur sait faire. Aucun réglage logiciel ne rendra ce modèle temps réel sur ce processeur.
- Non mesuré : carte graphique (DirectML / GPU dédié), processeurs de bureau, Apple Silicon. Le modèle 8 bits s'écarte du 32 bits de −22 dB : à valider à l'oreille (`Tests/output/onnx_fp32_voice.wav` et `onnx_int8_voice.wav`).

## 2. Conséquence : fonctionnement « Capture puis lecture »

Comme l'analyse est plus lente que la lecture, le plugin travaille en deux temps :

1. **Capture** : pendant que le DAW joue, le plugin enregistre l'audio et sa position sur la timeline (3 minutes max pour l'instant).
2. **Analyse** : un fil d'arrière-plan sépare l'enregistrement en stems.
3. **Lecture** : dès que le DAW rejoue cette zone, le plugin sort `gain_voix × Voice + gain_reverb × Reverb + gain_bruit × Noise`. Ce mélange ne coûte presque rien : pas de charge processeur, pas de latence, faders en temps réel.

Hors de la zone analysée, le son passe tel quel. Si l'audio de la piste change, il faut recapturer.

## 2 bis. Sortir le résultat du plugin

Le résultat est fait pour redevenir un fichier audio dans le projet, afin que le plugin puisse être retiré.

- **Entrée** : capture depuis la timeline, ou fichier audio déposé sur le plugin (wav, aiff, flac, mp3, ogg ; 10 minutes max ; converti à la fréquence du projet).
- **Forme d'onde** : gris = original, blanc = voix isolée, trait rouge = position de lecture.
- **Pré-écoute** : le bouton lecture joue le passage depuis le plugin, DAW à l'arrêt, avec les réglages en cours.
- **Glisser-déposer** : depuis la forme d'onde, on glisse le mix avec les réglages en cours ; depuis une icône de stem, ce stem seul. Fichiers WAV 32 bits flottants, écrits dans le dossier temporaire `Swell Split`.
- **Export** : écrit le mix et les trois stems dans un dossier choisi.

Vérifié par `Plugin/Tests/HostSimulation.cpp` : le fichier mix exporté est identique à la sortie du plugin, les trois stems exportés se resomment à l'entrée (−149,5 dB), la pré-écoute est identique au mix exporté, un fichier déposé donne la même voix que la capture.

## 3. Ce qui existe

| Élément | Emplacement | Vérification |
|---|---|---|
| Export ONNX du modèle | `Prototype/export_onnx.py` → `Engine/models/voice_isolator_offline.onnx` (257 Mo) et `_int8.onnx` (67 Mo) | sortie identique à PyTorch (−134 dB) |
| Opérateur ONNX `swell::SelectiveScan` | `Engine/native/` | idem |
| Interface abstraite | `Engine/include/swell/SeparationEngine.h` | — |
| Moteur C++ | `Engine/src/` : `IsolatorEngine`, `PhaseMatch`, `ResidualSplit`, `Resampler`, `Fft` | stems identiques au prototype Python : voix −124 dB, reverb −120 dB, bruit −110 dB ; somme = entrée à −150 dBFS |
| Outil en ligne de commande | `Engine/cli/` → `swell_split_cli.exe` | testé en 48 kHz et 44,1 kHz |
| Plugin JUCE | `Plugin/Source/` : `PluginProcessor`, `PluginEditor`, `Parameters/`, `DSP/` | VST3 et Standalone compilés ; test sans DAW `Plugin/Tests/HostSimulation.cpp` (pilote le vrai processeur avec une fausse timeline) : gains à 0 dB → sortie = entrée (−149,5 dB), solo Voice = stem Voice de l'outil en ligne de commande (identique au bit près), bypass exact, analyse de 6 s mono en 11,3 s (Fast). **Pas encore testé dans un vrai DAW, interface non vérifiée à l'écran.** |

Paramètres du plugin : gain par stem (−60 à +12 dB, −60 = silence), mute, solo, gain d'entrée, gain de sortie, dry/wet, bypass, qualité (Fast / Best). Gains lissés sur 20 ms. Vumètres par stem.

## 4. Compiler

Prérequis : Visual Studio Build Tools 2022 (C++), CMake ≥ 3.22. JUCE 9.0.6 est dans `ThirdParty/JUCE`, ONNX Runtime 1.32.0 dans `ThirdParty/onnxruntime` (extrait du paquet NuGet officiel `Microsoft.ML.OnnxRuntime`).

```powershell
cmake -S Plugin -B Plugin/build -G "Visual Studio 17 2022" -A x64
```

```powershell
cmake --build Plugin/build --config Release --target SwellSplit_VST3 SwellSplit_Standalone
```

Résultat : `Plugin/build/SwellSplit_artefacts/Release/VST3/Swell Split.vst3` (dossier complet, avec `onnxruntime.dll` et les modèles dans `Contents/Resources`). Installation : copier ce dossier dans `C:\Program Files\Common Files\VST3\`.

Outil en ligne de commande seul :

```powershell
cmake -S Engine -B Engine/build -G "Visual Studio 17 2022" -A x64
```

```powershell
cmake --build Engine/build --config Release
```

```powershell
Engine\build\Release\swell_split_cli.exe entree.wav dossier_sortie --model Engine\models\voice_isolator_offline_int8.onnx
```

Régénérer les modèles : `Prototype\.venv311\Scripts\python Prototype\export_onnx.py`, puis `Engine\native\build.bat "<dossier Visual Studio>"` pour la bibliothèque utilisée par les contrôles Python (`Benchmarks/check_onnx.py`).

## 5. Limites connues

- **Pas de temps réel** avec ce modèle sur ce type de processeur (voir section 1).
- Les stems analysés ne sont **pas enregistrés dans le projet du DAW** : à la réouverture il faut recapturer, ou mieux, glisser le résultat sur une piste avant de fermer (section 2 bis).
- **Glisser-déposer vers le DAW : non testé dans un DAW.** Le plugin écrit le fichier et lance le glisser-déposer du système ; l'acceptation dépend de l'hôte. Le bouton d'export sert de secours.
- Capture limitée à 3 minutes, une seule zone à la fois.
- Chaque canal stéréo est traité séparément (temps doublé).
- Interface : noir et blanc, logo Swell Audio, icônes (`Plugin/Source/UI/`). Roue de réglages : couleur d'accent (7 choix), taille (75 à 200 %), qualité. Fenêtre redimensionnable par le coin (proportions fixes) ; taille et couleur sont gardées dans l'état du plugin. Vérifié par capture d'image seulement, pas à la souris. Pas encore de presets, A/B, ni de mode temps réel léger.
- AU / macOS : code rendu portable (scan sans AVX2 hors MSVC, OpenMP facultatif, CMake par plateforme) mais **rien n'est compilé ni testé sur Mac** : voir [MAC.md](MAC.md).
- Le runtime OpenMP de Microsoft (`vcomp140.dll`, redistribuable Visual C++) doit être présent sur la machine.
- Voix chantée et comparaison d'écoute avec dxSplit : toujours non faites.

## 6. Licences à régler avant de vendre

| Composant | Licence | À faire |
|---|---|---|
| Inworld Voice Isolator (code et poids) | Apache-2.0 | joindre la licence et la mention d'origine |
| ONNX Runtime | MIT | joindre la licence et `ThirdPartyNotices.txt` |
| JUCE 9 | AGPLv3 **ou** licence commerciale JUCE | vendre un plugin fermé exige la licence JUCE : vérifier les conditions et paliers sur juce.com avant la mise en vente |
| Prises DAPS utilisées pour les tests | CC BY-NC | ne pas les distribuer ni s'en servir dans la communication |
