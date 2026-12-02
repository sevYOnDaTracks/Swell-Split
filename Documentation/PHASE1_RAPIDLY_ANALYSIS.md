# Phase 1 — Analyse de Rapidly SDK et prototype de séparation

Date : 2026-12-02 — SDK analysé : `rapidly-labs/rapidly-sdk` v1.2.0 (commit `67ddc55`), cloné dans `ThirdParty/rapidly-sdk`.
Machine de développement et de mesure : **Windows 11 x64, CPU Intel**. Tous les chiffres ci-dessous sont mesurés sur cette machine, en **mode démo (sans clé)**.

## 1. Ce que le SDK est réellement

- Bibliothèque native C (`include/RapidlyEngine.h`, 1 seul header) + binaires précompilés : `windows-x64`, `windows-x86`, `macos` (dylib universelle arm64 + x86_64), `RapidlyEngine.xcframework` signé, `linux-x64/arm64`, iOS, Android. Pas de sources, pas de GPU, inférence CPU (Intel IPP ici, vDSP/NEON sur Apple Silicon).
- Bindings : Python (`pip install rapidly`, ctypes), Swift, Kotlin. Exemple C++ : `examples/process-file`.
- Modèles `.rapidly` livrés (tous entraînés à 48 kHz, modèle mono) :

| Famille | Latences | Bus de sortie |
|---|---|---|
| `speech-denoise` | 11, 21, 32, 32 micro, 96 ms | Dialogue, Noise |
| `speech-denoise-dereverb` | 11, 21, 32, 32 micro, 96 ms | **Dialogue, Reverb, Noise** |
| `music-stem-separation` | 96 ms | vocals, bass, guitar, drums, piano, residual |

Le modèle 96 ms est confirmé. Swell Split utilise la famille `speech-denoise-dereverb` : Voice = Dialogue, Reverb = Reverb, Noise = Noise.

Modes du plugin, sur des modèles réellement livrés :

| Mode | Modèle | Latence annoncée par le moteur (48 kHz) |
|---|---|---|
| LIVE | `speech-denoise-dereverb-11ms` | 512 éch. = 10,67 ms |
| STUDIO | `speech-denoise-dereverb-32ms` | 1536 éch. = 32 ms |
| ULTRA | `speech-denoise-dereverb-96ms` | 4608 éch. = 96 ms |

## 2. Faits d'API qui dictent l'architecture (vérifiés par mesure)

1. **Une seule sortie mixée par processeur.** Il n'existe aucun appel renvoyant plusieurs bus. La sortie est la somme des bus pondérée par `RAPIDLY_PARAM_BUS_GAINS + i` (plage 0…100, défaut 1). Pour obtenir trois stems séparés (vumètres, solo, export), il faut **trois processeurs** alimentés par la même entrée, chacun avec un bus à 1 et les autres à 0. Coût : 3 inférences. Alternative moins chère pour le rendu final seul : un processeur avec les trois gains réglés directement (mais plus de vumètre par stem).
2. **Les trois bus se resomment exactement à l'entrée.** Hors passages filigranés : Voice + Reverb + Noise = sortie « gains à 1 » à −138 dB, et sortie « gains à 1 » = entrée à −137 dB. La séparation est donc un masquage complémentaire : la reconstruction parfaite est garantie par construction (sous licence).
3. **Le flux rendu est déjà aligné sur l'entrée.** L'échantillon de sortie 0 correspond à l'échantillon d'entrée 0 (décalage mesuré par intercorrélation : 0). La latence n'apparaît que comme une retenue temps réel : le moteur ne rend rien avant d'avoir reçu ~1 latence, puis rend par sauts (hop 256 ou 512). Retenue maximale mesurée (poussé − rendu) ≤ `latencyInSamples` pour tous les modèles, toutes les fréquences et tous les buffers testés (32 à 2048). **Le plugin doit donc déclarer `latencyInSamples` au DAW** et retarder le signal Dry du même nombre d'échantillons.
4. **`latencyInSamples` est exprimé en échantillons hôte** : 4608 à 44,1 et 48 kHz, 9216 à 88,2 et 96 kHz (ULTRA). À 44,1 kHz cela fait 104,5 ms, pas 96. Le moteur accepte 44,1 / 48 / 88,2 / 96 kHz directement ; pas de rééchantillonneur externe nécessaire à ce stade.
5. **Stéréo** : accepté (2 canaux), `numOfModelChannels` = 1. La composante Side de la somme des stems est identique à celle de l'entrée (−133 dB), l'image stéréo de la somme est donc préservée. Le comportement par stem (masque commun ou par canal) reste à qualifier sous licence.
6. **Thread** : un processeur = un seul thread à la fois. `rapidlyAddAudio*` / `rapidlyGetAudio*` n'ont pas de garantie temps réel documentée (allocation, verrous) : à vérifier avant de les appeler dans le callback audio ; sinon thread d'inférence + FIFO lock-free.
7. Autres paramètres : `MAXATTENUATION` (−96…0 dB), `SENSITIVITY` (−100…100 %), `MASKEXTRAPOLATION` (défaut 1), sensibilité par bus.

## 3. Licence — point bloquant

- Logiciel propriétaire (Rapidly Labs AS, Norvège). **Sans clé, tout fonctionne mais la sortie est filigranée** (« audibly degrades its output »).
- Filigrane mesuré : salves de ~2 s de signal fortement dégradé environ toutes les 17 s (~14 % du temps), à des instants différents à chaque exécution et pour chaque processeur.
- Types de clé : `lk_` (hors ligne, perpétuelle ou datée, par modèle et par latence), `sk_` (abonnement à l'usage, clé sur un backend), `ak_` (activation par appareil, vérification en ligne périodique).
- **Essai officiel** : rapidly.io annonce « Free 30-day trial license, no watermark » (bouton *Request trial* / formulaire de contact). Support et émission de clés : support@rapidly.io ; commercial : sales@rapidly.io. Aucun tarif publié.
- **Redistribution commerciale** : autorisée uniquement avec une licence valide et un accord commercial ; embarquer les binaires dans son propre produit est permis (art. 1a), redistribuer le SDK seul est interdit (4b), charger un modèle non couvert ou contourner le filigrane est interdit (4c). Pour un plugin vendu à des utilisateurs finaux, il faut négocier avec Rapidly le type de clé (`lk_` par produit, ou `ak_` par appareil avec un backend Swell Audio qui relaie les activations). `NOTICE.txt` (Monocypher, etc.) doit accompagner le produit.
- Conséquence : **aucun contournement n'est tenté**. La clé se fournit par `RAPIDLY_LICENSE_KEY` ou `RAPIDLY_LICENSE_FILE` ; le prototype l'enregistre avant de créer les processeurs.

## 4. Prototype

```
Prototype/rapidly_binding.py   binding ctypes minimal sur l'API C du header
Prototype/swell_engine.py      séparation Voice/Reverb/Noise + métriques
Prototype/separate.py          CLI : WAV -> voice / reverb / noise / reconstructed + report.json
Prototype/probe_sdk.py         interroge tous les modèles (latence, bus, paramètres)
Tests/make_test_fixture.py     mélange de test à références connues
Benchmarks/compare_models.py   comparaison des modèles (SI-SDR, STOI, coût)
```

Commandes (PowerShell, depuis `Prototype`) :

```powershell
python -m venv .venv
.venv\Scripts\python -m pip install numpy scipy soundfile psutil pystoi
.venv\Scripts\python probe_sdk.py 48000
.venv\Scripts\python separate.py chemin\vers\fichier.wav --mode ULTRA --out sortie
.venv\Scripts\python ..\Benchmarks\compare_models.py
```

Sorties : `voice.wav`, `reverb.wav`, `noise.wav`, `reconstructed.wav` en float32, à la fréquence d'entrée, alignés à l'échantillon, **sans normalisation**, plus `report.json`.

Le binding choisit le binaire selon la plateforme (`bin/macos/libRapidlyEngine.dylib` sur Mac) : le prototype est prévu pour tourner tel quel sur le MacBook M4 Pro, ce qui n'a **pas** été exécuté ici.

## 5. Résultats mesurés (mode démo, filigrané)

Fixture : `Tests/fixtures/speech_mono/mix.wav`, 36,1 s, 48 kHz, voix de synthèse SAPI (FR + EN) + réverbération synthétique (RT60 0,7 s, DRR 3 dB) + bruit rose et ronflette 50 Hz (SNR 10 dB). C'est une entrée de test à références connues, pas un enregistrement réel.

Mesures fiables (indépendantes du filigrane) :

| Modèle | Latence annoncée | Retenue temps réel (buffer 512) | 3 stems, facteur temps réel | Charge (1 cœur) | RAM 3 processeurs |
|---|---|---|---|---|---|
| 11 ms | 512 éch. | 256 | 2,3–2,4× | 41–44 % | ~15 Mo |
| 21 ms | 1024 | 512 | 1,9–2,0× | 50–53 % | ~23 Mo |
| 32 ms | 1536 | 1024 | 3,0–3,8× | 26–33 % | ~20 Mo |
| 32 ms micro | 1536 | 1024 | 12–17× | 6–8 % | ~8 Mo |
| 96 ms | 4608 | 4144 | 3,0–4,1× | 24–34 % | ~20 Mo |

- Les temps incluent l'appel via Python/ctypes sur un portable Intel en usage courant et varient de ±30 % d'une exécution à l'autre. Ils sont nettement inférieurs aux chiffres du README (27× par instance sur Ryzen AI MAX+) ; à remesurer en C++ et sur le M4 Pro.
- Les modèles 11 et 21 ms coûtent plus cher que 32 et 96 ms (hop de 256, ou réseau plus lourd) : LIVE n'est pas le mode le plus léger.
- Alignement : décalage 0 échantillon ; reconstruction exacte hors filigrane (−137 dB).

Mesures de qualité : **non valides en mode démo.** Exemple ULTRA : SI-SDR voix 1,5 à 2,8 dB (entrée : 2,2 dB), STOI 0,88–0,91 (entrée : 0,85), reconstruction −1,6 à −2,6 dB, +17 dB d'énergie entre 8 et 16 kHz dans le stem voix. Ces valeurs changent à chaque exécution et reflètent surtout les salves du filigrane, pas le modèle. Elles ne permettent ni de classer les modèles ni de juger la séparation. Résultats bruts : `Benchmarks/results/*.json`.

## 6. Ce qui n'est pas fait / pas vérifié

- Qualité sonore réelle (voix, dé-réverbération, débruitage, artefacts, transitoires, aigus) : bloquée par la licence.
- Exécution sur macOS Apple Silicon : non testée.
- Voix chantée et enregistrements réels : non testés (seule une voix de synthèse l'a été).
- Comparaison avec Accentize dxSplit : à faire à l'écoute, mêmes fichiers, une fois la clé obtenue.
- Sûreté temps réel des appels du SDK (allocations, verrous) : non mesurée.
- Comportement stéréo par stem : à qualifier sous licence.

## 7. Suite

1. Demander la clé d'essai 30 jours à Rapidly (couvrant au minimum `speech-denoise-dereverb` en 11, 32 et 96 ms) et poser la question du modèle de licence pour un plugin VST3/AU vendu.
2. Relancer `compare_models.py` et `separate.py` avec la clé, sur la fixture et sur des enregistrements réels (parlé et chanté), puis écoute comparative avec dxSplit.
3. Si la qualité est validée : plugin JUCE avec `SeparationEngine` (interface) et `RapidlyEngine` (3 processeurs, FIFO, latence = `latencyInSamples`, Dry retardé d'autant).
