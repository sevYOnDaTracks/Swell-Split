# Phase 1B — Moteur 100 % open source (DeepFilterNet3 + WPE)

Date : 2026-12-02 — Machine : Windows 11 x64, CPU Intel. Tous les chiffres sont mesurés, sans filigrane.

## Pourquoi

Rapidly SDK n'est gratuit que 30 jours ; le vendre dans un plugin exige une licence payante. Cette phase teste ce qu'on obtient avec des briques gratuites et utilisables commercialement.

## Briques

| Brique | Rôle | Licence | Remarque |
|---|---|---|---|
| DeepFilterNet 0.5.6 (modèle DeepFilterNet3) | débruitage, 48 kHz | MIT / Apache-2.0 | réseau neuronal, conçu pour le temps réel |
| nara_wpe 0.0.11 | dé-réverbération WPE | MIT | traitement du signal classique, version « fichier entier » ici |

Chaîne : `entrée → DeepFilterNet3 → WPE → Voice`, avec `Noise = entrée − débruité` et `Reverb = débruité − dé-réverbéré`. Les trois stems se resomment donc exactement à l'entrée (mesuré : −162 dB).

Environnement : Python 3.11 dans `Prototype/.venv311` (DeepFilterNet n'a pas de paquet pour Python 3.13), PyTorch 2.2.2 CPU.

```powershell
cd Prototype
.venv311\Scripts\python ..\Benchmarks\compare_oss.py --save-audio
```

Fichiers : `Prototype/oss_engine.py`, `Benchmarks/compare_oss.py`, résultats dans `Benchmarks/results/oss_mono_48k.*`, stems audio dans `Tests/output/oss_mono_48k/`.

## Résultats sur la fixture

Fixture : voix de synthèse FR + EN, réverbération synthétique (RT60 0,7 s, DRR 3 dB), bruit rose + ronflette (SNR 10 dB), 36 s, mono, 48 kHz. Entrée : SI-SDR 2,19 dB, STOI 0,852.

| Configuration | SI-SDR voix | STOI | Bruit restant dans Voice | Réverb restante dans Voice | Aigus 8–16 kHz | Vitesse |
|---|---|---|---|---|---|---|
| DFN3 seul | 4,46 dB | 0,903 | −18,9 dB | −5,8 dB | −7,8 dB | 21× temps réel |
| DFN3 → WPE 30 taps | 4,92 dB | 0,909 | −19,3 dB | −6,6 dB | −7,8 dB | 1,1× |
| DFN3 → WPE 60 taps | 4,95 dB | 0,909 | −19,4 dB | −6,7 dB | −7,8 dB | 0,5× |
| WPE 60 taps → DFN3 | 5,42 dB | 0,916 | −18,2 dB | −6,8 dB | −7,9 dB | 0,6× |
| DFN3 + post-filtre → WPE | 4,77 dB | 0,906 | −21,0 dB | −6,5 dB | −9,0 dB | 0,5× |

Étages isolés (contre la voix propre) :

| Test | SI-SDR | Constat |
|---|---|---|
| DFN3 sur voix propre | 37,8 dB | transparent jusqu'à 16 kHz (−0,2 dB), coupe 16–22 kHz (−16 dB) |
| DFN3 sur voix + bruit | 14,7 dB | bon débruitage, mais −6 dB entre 8 et 16 kHz |
| DFN3 sur voix + réverb | 4,8 dB (entrée 2,9) | retire un peu de réverbération |
| WPE sur voix + réverb | 4,4 dB (entrée 2,9) | gain de 1,5 dB seulement |
| DFN3 sur une vraie voix sèche (`Swell_voix-seche_…`, 1 s, 44,1 kHz) | — | la voix est atténuée de 9 dB : le modèle la traite en partie comme du bruit |

## Lecture

- **Bruit : utilisable.** DeepFilterNet3 retire ~19 dB de bruit et tourne à 21× le temps réel sur ce CPU. Défauts mesurés : perte d'aigus dès qu'il y a du bruit, et coupure au-dessus de 16 kHz.
- **Réverbération : insuffisant.** WPE mono n'enlève qu'environ 1 dB de réverbération en plus, le stem Reverb est mauvais (SI-SDR négatif) et le calcul est plus lent que le temps réel. Ce n'est pas un stem « Reverb » vendable.
- **Voix chantée ou traitée : risque sérieux.** Sur le seul vrai fichier testé, DeepFilterNet3 enlève 9 dB à la voix. Un seul fichier d'une seconde ne suffit pas à conclure, mais le modèle est entraîné sur de la parole.
- **Reconstruction : parfaite**, par construction.

En l'état, cette chaîne gratuite donne un débruiteur de parole correct, pas un concurrent de dxSplit.

## Limites de cette mesure

- Fixture synthétique (voix de synthèse, salle simulée) : les ordres de grandeur sont fiables, pas les valeurs absolues.
- Aucune écoute : je ne peux pas juger les artefacts à l'oreille, seuls les fichiers dans `Tests/output/oss_mono_48k/` le permettent.
- Stéréo et autres fréquences d'échantillonnage : non mesurés sur ce moteur.
- WPE testé en version hors ligne uniquement ; la version temps réel fait en général moins bien.
- Rapidly n'a pas pu servir de référence (filigrane).

## Options pour la suite

1. **Entraîner un modèle Swell** à trois sorties (voix / réverb / bruit) sur des données libres. C'est la seule voie gratuite en licence qui vise le niveau de dxSplit. Coût : du temps GPU, des semaines de travail, résultat non garanti.
2. **Sortir un débruiteur gratuit d'abord** (Voice / Noise, sans stem Reverb), basé sur DeepFilterNet3, pour valider le plugin JUCE et la marque.
3. **Chercher d'autres modèles de dé-réverbération libres** (plus lourds, souvent non temps réel, licences à vérifier une par une) avant de décider.

---

# Mise à jour — comparatif des candidats et moteur retenu (2026-12-02)

## Candidats mesurés (12 s de la fixture, mono, 48 kHz)

SI-SDR de la voix obtenue ; entrées : voix + bruit 11,2 dB, voix + réverb 2,7 dB, mélange 2,1 dB.

| Brique | Licence | Débruitage | Dé-réverb | Mélange | STOI | Vitesse (Core Ultra 7 255U) |
|---|---|---|---|---|---|---|
| DeepFilterNet3 | MIT/Apache-2.0 | 16,1 | 4,9 | 4,5 | 0,899 | 21× temps réel |
| DPDFNet-8 48 kHz | Apache-2.0 | 15,6 | 4,2 | 4,2 | 0,895 | 1,8× |
| Inworld Voice Isolator v1 (hors ligne) | Apache-2.0 | 16,5 | 12,5 | 11,1 | 0,963 | 0,1× |
| Inworld Voice Isolator v1 temps réel (20 ms d'anticipation) | Apache-2.0 | 16,9 | 9,6 | 10,0 | 0,955 | 0,1× |
| anvuew dereverb_room (BS-RoFormer) | GPL-3.0 | 10,1 (ne débruite pas) | 12,6 | 9,3 | 0,950 | 0,2× |
| WPE 60 taps | MIT | 11,7 | 4,2 | 3,5 | 0,874 | 0,2× |

Résultats bruts : `Benchmarks/results/candidates_mono_12s.*`.

- Inworld Voice Isolator est le seul modèle sous licence permissive qui retire vraiment la réverbération (24 dB en hors ligne, 18 dB en causal).
- Il est environ 10 fois trop lent pour le temps réel sur ce processeur en PyTorch 2.2 / Python. L'accélération possible (ONNX Runtime, quantification, carte graphique) n'est pas mesurée.
- anvuew est aussi bon en dé-réverbération mais sa licence GPL-3.0 imposerait de publier le plugin en GPL.
- Sur une voix propre, Inworld coupe au-dessus de 16 kHz (−28 dB) et perd ~2 dB entre 8 et 16 kHz.

## Moteur retenu (`Prototype/residual_split.py`, `stems_from_voice`)

1. `v` = Inworld Voice Isolator (entrée complète).
2. **Recalage de phase** : filtre FIR court (−64…+192 échantillons, moindres carrés) qui replace `v` sur l'enregistrement. Sans lui, sur des prises réelles, la voix isolée est quasi décorrélée de l'entrée (corrélation −0,06 à −0,19) et « entrée − voix » contient une copie déphasée de la voix.
3. **Partage du reste** : `Noise` = plancher stationnaire de `entrée − voix` (percentile glissant par fréquence), `Reverb` = le reste. Un seul modèle neuronal, donc plus de fuite de voix due à l'écart entre deux modèles.

La somme des trois stems redonne l'entrée (−170 dB ou mieux).

Effet mesuré sur la fixture :

| | Ancien (DFN − isolateur) | Retenu |
|---|---|---|
| SI-SDR voix | 11,1 dB | 10,6 dB |
| SI-SDR stem Reverb | −4,2 dB | 7,0 dB |
| SI-SDR stem Noise | −6,5 dB | −0,2 dB |
| Voix dans le stem Reverb | −8,3 dB | −40 dB |

Effet mesuré sur trois prises réelles DAPS (44,1 kHz, appareils grand public en pièce) : niveau du résidu `entrée − voix` de −21 dB à environ −31 dB, corrélation voix/entrée de ~−0,1 à ~0,9.

## Limites connues

- Stem Noise encore imparfait : un bruit non stationnaire (porte, clavier, musique) part dans Reverb.
- Voix chantée, stéréo et 44,1/96 kHz natifs : non testés avec ce moteur.
- Un bug d'alignement (intercorrélation simple accrochée sur la période de la voix) a faussé les premiers stems des prises DAPS ; corrigé par GCC-PHAT (`oss_stages.gcc_phat_lag`). Les fichiers de `Demo/prises_reelles` (première version) sont à ignorer au profit de `Demo/prises_reelles_v2`.
- Les prises DAPS sont sous licence CC BY-NC : tests internes uniquement.
- Aucune écoute de ma part : les jugements viennent des mesures et du retour de l'utilisateur.
