DeepFilterNet 0.5.6 (DeepFilterNet3) + nara_wpe 0.0.11, offline, CPU - 2026-12-02 14:18:11
input: SI-SDR 2.19 dB, STOI 0.852

| config | voice SI-SDR | STOI | noise left | reverb left | voice kept | reverb SI-SDR | noise SI-SDR | HF 8-16k | recon | RTF |
|---|---|---|---|---|---|---|---|---|---|---|
| DFN3 only (no dereverb) | 4.46 | 0.903 | -18.9 | -5.8 | -3.07 | 0.0 | -5.33 | -7.79 | -162.3 | 21.1 |
| DFN3 -> WPE taps30 | 4.92 | 0.909 | -19.3 | -6.6 | -3.09 | -3.32 | -5.33 | -7.81 | -162.2 | 1.1 |
| DFN3 -> WPE taps60 | 4.95 | 0.909 | -19.4 | -6.7 | -3.1 | -2.91 | -5.33 | -7.81 | -162.2 | 0.5 |
| DFN3 -> WPE taps60 delay2 | 4.95 | 0.909 | -19.8 | -7.0 | -3.3 | -4.89 | -5.33 | -8.32 | -162.1 | 0.5 |
| WPE taps60 -> DFN3 | 5.42 | 0.916 | -18.2 | -6.8 | -2.68 | -1.73 | -4.42 | -7.87 | -157.8 | 0.6 |
| DFN3+postfilter -> WPE taps60 | 4.77 | 0.906 | -21.0 | -6.5 | -3.15 | -6.81 | -5.3 | -8.99 | -161.9 | 0.5 |
