2026-12-02 15:20:13 - Intel64 Family 6 Model 181 Stepping 0, GenuineIntel

## Stages alone

inputs: voice+noise SI-SDR 11.2 dB, voice+reverb SI-SDR 2.7 dB, mix SI-SDR 2.1 dB

| stage | licence | RT | speed x | denoise SI-SDR | dereverb SI-SDR | reverb left | clean SI-SDR | clean HF 8-16k | clean HF 16-22k | mix SI-SDR | mix STOI |
|---|---|---|---|---|---|---|---|---|---|---|---|
| dfn3 | MIT/Apache-2.0 | True | 21.0 | 16.1 | 4.9 | -6.0 | 37.6 | -0.7 | -13.7 | 4.5 | 0.899 |
| dpdfnet8 | Apache-2.0 | True | 1.8 | 15.6 | 4.2 | -3.6 | 16.9 | -0.7 | -19.3 | 4.2 | 0.895 |
| iso_offline | Apache-2.0 | False | 0.1 | 16.5 | 12.5 | -24.3 | 38.8 | -2.2 | -28.1 | 11.1 | 0.963 |
| iso_rt | Apache-2.0 | True | 0.1 | 16.9 | 9.6 | -18.0 | 22.5 | -0.8 | -30.2 | 10.0 | 0.955 |
| wpe60 | MIT | False | 0.2 | 11.7 | 4.2 | -2.4 | 37.5 | -0.0 | -0.0 | 3.5 | 0.874 |
| anvuew_room | GPL-3.0 | False | 0.2 | 10.1 | 12.6 | -27.2 | 15.0 | -0.2 | -1.3 | 9.3 | 0.95 |

## Three-stem chains on the full mix

| chain | RT | voice SI-SDR | STOI | reverb SI-SDR | noise SI-SDR | noise left | reverb left | HF 8-16k | recon |
|---|---|---|---|---|---|---|---|---|---|
| dfn3 | iso_offline(mix) | False | 11.12 | 0.963 | -4.23 | -6.48 | -16.5 | -23.6 | -3.2 | -158.7 |
| dfn3 | iso_rt(mix) | True | 10.0 | 0.955 | -5.82 | -6.48 | -13.0 | -18.6 | -0.9 | -158.8 |
| dfn3 | iso_rt(denoised) | True | 7.23 | 0.932 | 0.81 | -6.48 | -21.2 | -11.7 | -11.1 | -161.8 |
| dpdfnet8 | iso_rt(mix) | True | 10.0 | 0.955 | 0.12 | -3.5 | -13.0 | -18.6 | -0.9 | -158.8 |
| dfn3 | anvuew_room(denoised) | False | 8.63 | 0.944 | 3.05 | -6.48 | -22.0 | -18.0 | -10.7 | -159.9 |
| dfn3 | wpe60(denoised) | False | 5.12 | 0.907 | -3.68 | -6.48 | -18.0 | -7.7 | -10.3 | -161.9 |
