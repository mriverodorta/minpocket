from pathlib import Path
import sys

source = Path(sys.argv[1]) / "drivers/power/supply/rk817_charger.c"
text = source.read_text()

def replace(old, new):
    global text
    if text.count(old) != 1:
        raise SystemExit("Unexpected RK817 v4 source anchor")
    text = text.replace(old, new, 1)

replace("static int rk817_select_boot_soc(", Path(__file__).with_name("rk817-hold-soc.inc").read_text() +
        "static int rk817_select_boot_soc(")
replace("u32 boot_charge_mah;\n\tbool first_boot;",
        "u32 boot_charge_mah;\n\tunsigned int input_status;\n\tbool first_boot;")
start = text.index("\t\t\tcharger->soc = rk817_select_boot_soc(")
end = text.index("\n", text.index("table_soc, charger->soc);", start))
old = text[start:end]
replace(old, """			ret = regmap_read(rk808->regmap, RK817_SYS_STS, &input_status);
			if (minpocket_rk817_hold_saved_soc(off_cnt,
				    !ret && !(input_status & RK817_PLUG_IN_STS),
				    charger->soc, boot_soc, table_soc))
				dev_info(charger->dev,
					 "MinPocket RK817: held saved SoC after short power-off\\n");
			else
				charger->soc = rk817_select_boot_soc(charger, boot_soc,
								 table_soc, charger->soc);""")
replace('''		} else {
			dev_dbg(charger->dev,
				"coulomb counter invalid, keeping saved soc\\n");
		}''', '''		} else {
			table_soc = power_supply_batinfo_ocv2cap(bat_info, bat_uv, 20);
			if (table_soc >= 0 && table_soc <= 5 && table_soc * 1000 < charger->soc)
				charger->soc = table_soc * 1000;
			dev_info(charger->dev,
				 "MinPocket RK817: invalid counter, boot estimate %d\\n",
				 charger->soc);
		}''')
source.write_text(text)
