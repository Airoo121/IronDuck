from pathlib import Path
s=Path('work/pack_combo_v2_iso.py').read_text()
s=s.replace("src=ROOT/'outputs/Tekken 6 USA - Combo Display + Revised Stages + Rooms - TEST.iso'","src=ROOT/'outputs/Tekken 6 USA - Combo Display V2 + Revised Stages + Rooms - TEST.iso'")
s=s.replace("out=ROOT/'outputs/Tekken 6 USA - Combo Display V2 + Revised Stages + Rooms - TEST.iso'","out=ROOT/'outputs/Tekken 6 USA - Combo Display V3 + Revised Stages + Rooms - TEST.iso'")
s=s.replace('work/combo-v2-eboot.bin','work/combo-v3-eboot.bin').replace('work/combo-stages-eboot.bin','work/combo-v2-eboot.bin').replace('d81f52234dc2cf9cf365413794d384dcdf000400f90972277bac4964d5312b9f','418f97657aaa21c933977fde17d10cf92331533cb05a71a1dab3d488a6820814').replace('outputs/combo-v2-verification.json','outputs/combo-v3-verification.json')
Path('work/pack_combo_v3_iso.py').write_text(s)
