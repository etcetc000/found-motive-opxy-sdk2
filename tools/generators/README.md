# Table and sample generators

These scripts produced the generated C++ tables in `machines/`. They are kept so a
reviewer can see where the numbers come from. They are not run by any build.
Some of them read source audio from paths on Kieran's computer
(`/path/to/samples015`, `/path/to/samples016`). Those folders hold
the CC0 sample sources named in `CREDITS.md`, which are not part of this repository.
Change the paths to run them.

| Script | Produces |
| --- | --- |
| `kit013_tables.py`, `kit015_tables.py` | decay tables and drum patterns for Groove Kit, Bass, Guitar, Electric |
| `kit015_samples.py`, `kit016_groove.py`, `kit016_bfp.py` | Groove Kit sample data from Virtuosity Drums (CC0) |
| `kit016_guitar.py`, `kit018_guitar.py`, `kit018_chords.py` | Guitar sample data from Martin HD28 samples (CC0) and chord voicings |
| `kit028_guitar_pack.py`, `kit028b_guitar_shift9.py` | lossless size packing of the Guitar tables |
| `kit030_piano_table.py` | Piano's sine table |
