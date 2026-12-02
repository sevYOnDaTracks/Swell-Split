# SWELL SPLIT

Plugin de séparation audio par IA de Swell Audio : Voice / Reverb / Noise.

État : **phase 1 (analyse du SDK + prototype)**. Le plugin JUCE n'est pas commencé.
Le prototype fonctionne avec le vrai moteur Rapidly SDK 1.2.0, mais en mode démo filigrané tant qu'aucune clé n'est fournie : la qualité sonore n'est pas encore évaluable.

Rapports :
- [Documentation/PHASE1_RAPIDLY_ANALYSIS.md](Documentation/PHASE1_RAPIDLY_ANALYSIS.md) — Rapidly SDK (payant au-delà de l'essai)
- [Documentation/PHASE1B_OPEN_SOURCE_ENGINE.md](Documentation/PHASE1B_OPEN_SOURCE_ENGINE.md) — moteur gratuit DeepFilterNet3 + WPE, résultats mesurés

## Utilisation du prototype

```powershell
cd Prototype
python -m venv .venv
.venv\Scripts\python -m pip install numpy scipy soundfile psutil pystoi
.venv\Scripts\python separate.py chemin\vers\fichier.wav --mode ULTRA --out sortie
```

Modes : `LIVE` (11 ms), `STUDIO` (32 ms), `ULTRA` (96 ms).
Sorties : `voice.wav`, `reverb.wav`, `noise.wav`, `reconstructed.wav`, `report.json`.

Clé Rapidly (essai 30 jours à demander sur rapidly.io) :

```powershell
$env:RAPIDLY_LICENSE_KEY = "lk_..."
```

## Arborescence

```
Prototype/      binding ctypes, moteur de séparation, CLI
Tests/          générateur de fixture, fixtures, sorties
Benchmarks/     comparaison des modèles, résultats mesurés
Documentation/  rapports
ThirdParty/     rapidly-sdk (propriétaire, non redistribuable seul)
```
