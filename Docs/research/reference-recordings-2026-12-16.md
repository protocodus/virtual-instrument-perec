# Reference recordings (2026-12-16)

The recordings the models were measured against in listening rounds 2 to 4.
They were fetched for measurement only and are never committed or
redistributed. Each model's design names the ones it was set against beside
its constants in `Source/DSP/PerecInstruments.cpp`.

| Model | Recordings |
| --- | --- |
| Snare | Freesound CC0 340471, 434861, 449870, 556182, 614402, 673516 |
| Tom | Freesound CC0 111661, 221484, 378378, 529546, 809330, 809399 |
| Hi-hat | Freesound CC0 378377, 529538; Iowa MIS hihat.normal ff, mf |
| Cymbal | Iowa MIS 21ride.stick.normal ff, mf; 18crash.stick.normal ff |
| Chinese gong | Freesound CC0 150212, 376328, 406109, 634868; Iowa MIS 22tamtam ff, mf; 28tamtam ff |
| Darbuka | Freesound CC0 268709, 381442, 691753, 757913 |
| Taiko | Freesound CC0 486140, 486141, 801857 |
| Tabla | Freesound CC0 130428, 418377, 689550, 689551, 703482 |
| Udu | Freesound CC0 479245, 479248, 479250, 479252, 479253 |
| Teponaztli | Freesound CC0 11867, 375701, 373449 (other slit drums) |
| Mridangam | Freesound 228624 (thom), 228199 (tha), 227765 (dheem), 227777 (dhin), 227753 (cha), 228523 (thi); one uploader's stroke set |
| Kanjira | Freesound 26436, 26442 (high and low ganjira strokes) |
| Singing bowl | Freesound 271370, 835396 (set against), 841989, 280206 |
| Kendang | Freesound 348234 (bem), 670423 (kempyang side) |
| Maguaré | none found; the design is estimated |

The round-1 models (kick, conga, bongo, cajón, frame drum, triangle, shaker,
claves, woodblock) were set against the acoustics literature cited beside
their constants, not against recordings.

Iowa MIS is the University of Iowa Electronic Music Studios' instrument
samples (percussion). Round 4's recordings (mridangam, kanjira, singing bowl,
kendang) were found with a search that does not report licences, so not all
of them are known to be CC0; like every recording here they were used for
analysis only.

## How they were compared

Each stroke was described by its octave bands' share of the energy, each
band's decay, the attack, the spectral flatness and its partials, and a
render's distance to the mean of a model's recordings was the band shares'
difference in dB. The Chinese gong was set by its octave bands' level over
the first 5 s against the Iowa recording of the same size (22 and 28 in).
Distances per model and round are in the prototype's notes; the gaps that
remain are in the README's Known gaps.
