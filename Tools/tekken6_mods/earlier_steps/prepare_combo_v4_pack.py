from pathlib import Path
s=Path('work/pack_combo_v3_iso.py').read_text()
s=s.replace("src=ROOT/'outputs/Tekken 6 USA - Combo Display V2 + Revised Stages + Rooms - TEST.iso'","src=ROOT/'outputs/Tekken 6 USA - Combo Display V3 + Revised Stages + Rooms - TEST.iso'")
s=s.replace("out=ROOT/'outputs/Tekken 6 USA - Combo Display V3 + Revised Stages + Rooms - TEST.iso'","out=ROOT/'outputs/Tekken 6 USA - Combo Display V4 + Revised Stages + Rooms - TEST.iso'")
s=s.replace("elf=(ROOT/'work/combo-v3-eboot.bin')","elf=(ROOT/'work/combo-v4-eboot.bin')").replace("room=(ROOT/'work/combo-v2-eboot.bin')","room=(ROOT/'work/combo-v3-eboot.bin')")
s=s.replace('418f97657aaa21c933977fde17d10cf92331533cb05a71a1dab3d488a6820814','f15334adf2e52105fe01b015c0ac2a3b26c169812bc9c90ef27876b4baea2401').replace('outputs/combo-v3-verification.json','outputs/combo-v4-verification.json').replace('plus 5 draw cases','plus 10 two-sided draw cases')
Path('work/pack_combo_v4_iso.py').write_text(s)
