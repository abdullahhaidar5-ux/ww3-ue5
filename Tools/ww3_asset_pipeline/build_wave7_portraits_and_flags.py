#!/usr/bin/env python3
r"""
WW3 (UE 5.8) — Wave 7 Authentic 22 Chiefs of Staff Portraits + 22 Real Flags
=============================================================================
Builds:
  1. 22 crisp 512x320 PNG flags in:
       C:\WW3_Build\_Staging\Wave7\Flags\T_Flag_<CODE>.png
     and contact sheet:
       C:\WW3_Build\_Staging\Wave7\Flags\all_22_flags_sheet.png
  2. 22 crisp 512x512 Chief of Staff portraits in:
       C:\WW3_Build\_Staging\Wave7\Portraits\<CODE>_leader0.png
     plus contact sheet:
       C:\WW3_Build\_Staging\Wave7\Portraits\all_22_leaders_sheet.png
     and manifest JSON:
       C:\WW3_Build\_Staging\Wave7\Portraits\portraits_manifest.json

Usage:
  python build_wave7_portraits_and_flags.py --discover
  python build_wave7_portraits_and_flags.py --flags
  python build_wave7_portraits_and_flags.py --portraits
  python build_wave7_portraits_and_flags.py --all
"""

from __future__ import annotations

import argparse
import io
import json
import math
import time
import urllib.error
import urllib.parse
import urllib.request
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

from PIL import Image, ImageDraw, ImageEnhance, ImageFilter, ImageFont, ImageOps

USER_AGENT = "WW3RTSAssetTool/1.0 (https://github.com/ww3rts/asset-pipeline; contact=assets@ww3rts.local)"

LEGACY_FLAGS_DIR = Path(r"C:\WW3_Build\_Staging\UI_Processed\Flags")
WAVE7_FLAGS_DIR = Path(r"C:\WW3_Build\_Staging\Wave7\Flags")
WAVE7_PORTRAITS_DIR = Path(r"C:\WW3_Build\_Staging\Wave7\Portraits")
RAW_FLAGS_DIR = WAVE7_FLAGS_DIR / "_raw"
RAW_PORTRAITS_DIR = WAVE7_PORTRAITS_DIR / "_raw"
GENERATED_PORTRAITS_DIR = WAVE7_PORTRAITS_DIR / "_generated"

SPEC_MANIFEST_PATH = Path(r"C:\WW3_Build\Content\Data\ww3_spec_manifest.json")

FLAG_SIZE = (512, 320)
PORTRAIT_SIZE = (512, 512)


@dataclass(frozen=True)
class FactionDef:
    code: str
    faction_id: str
    faction_name: str
    existing_portrait_key: str
    flag_commons_titles: Tuple[str, ...]
    flag_wiki_pages: Tuple[str, ...]
    leader_name: str
    leader_title: str
    uniform_desc: str
    wiki_candidates: Tuple[Tuple[str, str], ...]  # (lang, page_title)
    commons_queries: Tuple[str, ...]
    palette: Dict[str, Any] = field(default_factory=dict)
    flag_enwiki_titles: Tuple[str, ...] = ()
    flag_arwiki_titles: Tuple[str, ...] = ()
    portrait_commons_titles: Tuple[str, ...] = ()
    portrait_bias_y: float = 0.22


FACTIONS: List[FactionDef] = [
    FactionDef(
        code="US",
        faction_id="usa",
        faction_name="United States",
        existing_portrait_key="/Game/UI/Portraits/US_leader0",
        flag_commons_titles=("File:Flag of the United States.svg",),
        flag_wiki_pages=("Flag_of_the_United_States",),
        leader_name="Gen. Dan Caine",
        leader_title="Chairman, Joint Chiefs of Staff",
        uniform_desc="USAF 4-star dress blue service coat, light blue shirt, dark blue tie, silver stars",
        wiki_candidates=(("en", "Dan_Caine"),),
        commons_queries=("Dan Caine", "John D. Caine", "General Dan Caine"),
        palette={
            "coat_rgb": [20, 31, 61],
            "shirt_rgb": [158, 189, 224],
            "tie_rgb": [15, 25, 56],
            "skin_rgb": [214, 174, 148],
            "hair_beard_rgb": [145, 145, 150],
            "beard_style": "clean_shaven",
            "headgear_type": "none",
            "headgear_rgb": [20, 31, 61],
            "rank_metal": "silver",
            "rank_rgb": [218, 222, 228],
        },
    ),
    FactionDef(
        code="GB",
        faction_id="uk",
        faction_name="United Kingdom",
        existing_portrait_key="/Game/UI/Portraits/GB_minister0",
        flag_commons_titles=("File:Flag of the United Kingdom.svg",),
        flag_wiki_pages=("Flag_of_the_United_Kingdom",),
        leader_name="ACM Sir Richard Knighton",
        leader_title="Chief of the Defence Staff",
        uniform_desc="RAF blue-grey No. 1 service dress, pale blue shirt, black tie, glasses, gold lace",
        wiki_candidates=(("en", "Richard_Knighton"),),
        commons_queries=("Richard Knighton", "Air Chief Marshal Richard Knighton"),
        palette={
            "coat_rgb": [54, 71, 97],
            "shirt_rgb": [194, 209, 224],
            "tie_rgb": [15, 18, 24],
            "skin_rgb": [217, 177, 152],
            "hair_beard_rgb": [168, 168, 172],
            "beard_style": "clean_shaven",
            "headgear_type": "none",
            "headgear_rgb": [54, 71, 97],
            "rank_metal": "gold",
            "rank_rgb": [224, 184, 62],
        },
    ),
    FactionDef(
        code="FR",
        faction_id="france",
        faction_name="France",
        existing_portrait_key="/Game/UI/Portraits/FR_minister2",
        flag_commons_titles=("File:Flag of France.svg",),
        flag_wiki_pages=("Flag_of_France",),
        leader_name="Gen. Fabien Mandon",
        leader_title="Chief of the Defence Staff",
        uniform_desc="French Air and Space Force dark slate-blue service coat, white shirt, dark tie, 5 silver stars",
        wiki_candidates=(("fr", "Fabien_Mandon"), ("en", "Fabien_Mandon")),
        commons_queries=("Fabien Mandon",),
        palette={
            "coat_rgb": [18, 26, 51],
            "shirt_rgb": [214, 219, 227],
            "tie_rgb": [13, 18, 36],
            "skin_rgb": [214, 174, 148],
            "hair_beard_rgb": [152, 152, 156],
            "beard_style": "clean_shaven",
            "headgear_type": "none",
            "headgear_rgb": [18, 26, 51],
            "rank_metal": "silver",
            "rank_rgb": [220, 224, 230],
        },
    ),
    FactionDef(
        code="DE",
        faction_id="germany",
        faction_name="Germany",
        existing_portrait_key="/Game/UI/Portraits/DE_leader0",
        flag_commons_titles=("File:Flag of Germany.svg",),
        flag_wiki_pages=("Flag_of_Germany",),
        leader_name="Gen. Carsten Breuer",
        leader_title="Chief of Defence",
        uniform_desc="Bundeswehr Heer grey service jacket, light grey shirt, black tie, crimson collar tabs, gold stars",
        wiki_candidates=(("en", "Carsten_Breuer"), ("de", "Carsten_Breuer")),
        commons_queries=("Carsten Breuer",),
        palette={
            "coat_rgb": [116, 114, 108],
            "shirt_rgb": [202, 206, 212],
            "tie_rgb": [24, 26, 30],
            "skin_rgb": [216, 178, 154],
            "hair_beard_rgb": [158, 158, 162],
            "beard_style": "clean_shaven",
            "headgear_type": "none",
            "headgear_rgb": [36, 40, 48],
            "rank_metal": "gold",
            "rank_rgb": [219, 184, 66],
        },
    ),
    FactionDef(
        code="IL",
        faction_id="israel",
        faction_name="Israel",
        existing_portrait_key="/Game/UI/Portraits/IL_leader0",
        flag_commons_titles=("File:Flag of Israel.svg",),
        flag_wiki_pages=("Flag_of_Israel",),
        leader_name="Lt. Gen. Eyal Zamir",
        leader_title="IDF Chief of the General Staff",
        uniform_desc="IDF olive-drab service shirt / jacket, open collar, Rav-Aluf crossed-sword/leaf insignia",
        wiki_candidates=(("en", "Eyal_Zamir"), ("he", "אייל_זמיר")),
        commons_queries=("Eyal Zamir",),
        palette={
            "coat_rgb": [86, 94, 64],
            "shirt_rgb": [86, 94, 64],
            "tie_rgb": [62, 68, 46],
            "skin_rgb": [204, 162, 134],
            "hair_beard_rgb": [140, 140, 144],
            "beard_style": "clean_shaven",
            "headgear_type": "none",
            "headgear_rgb": [86, 94, 64],
            "rank_metal": "silver",
            "rank_rgb": [205, 208, 212],
        },
    ),
    FactionDef(
        code="UA",
        faction_id="ukraine",
        faction_name="Ukraine",
        existing_portrait_key="/Game/UI/Portraits/UA_minister1",
        flag_commons_titles=("File:Flag of Ukraine.svg",),
        flag_wiki_pages=("Flag_of_Ukraine",),
        leader_name="Maj. Gen. Ihor Skybiuk",
        leader_title="Chief of the General Staff",
        uniform_desc="Ukrainian Armed Forces olive tactical/service uniform, trident insignia",
        wiki_candidates=(("en", "Ihor_Skybiuk"), ("uk", "Скибюк_Ігор_Анатолійович"), ("en", "Ihor_Skibiuk")),
        commons_queries=("Ihor Skybiuk", "Ihor Skibiuk", "Скибюк Ігор"),
        palette={
            "coat_rgb": [79, 88, 56],
            "shirt_rgb": [68, 76, 48],
            "tie_rgb": [54, 60, 40],
            "skin_rgb": [212, 173, 146],
            "hair_beard_rgb": [92, 86, 80],
            "beard_style": "stubble",
            "headgear_type": "none",
            "headgear_rgb": [79, 88, 56],
            "rank_metal": "gold",
            "rank_rgb": [214, 176, 62],
        },
    ),
    FactionDef(
        code="RU",
        faction_id="russia",
        faction_name="Russia",
        existing_portrait_key="/Game/UI/Portraits/RU_leader0",
        flag_commons_titles=("File:Flag of Russia.svg",),
        flag_wiki_pages=("Flag_of_Russia",),
        leader_name="Gen. Valery Gerasimov",
        leader_title="Chief of the General Staff",
        uniform_desc="Russian Armed Forces olive-grey general dress tunic, white/grey shirt, dark tie, red collar piping, gold star",
        wiki_candidates=(("en", "Valery_Gerasimov"), ("ru", "Герасимов,_Валерий_Васильевич")),
        commons_queries=("Valery Gerasimov",),
        palette={
            "coat_rgb": [69, 77, 64],
            "shirt_rgb": [198, 204, 198],
            "tie_rgb": [48, 52, 46],
            "skin_rgb": [212, 176, 152],
            "hair_beard_rgb": [168, 168, 170],
            "beard_style": "clean_shaven",
            "headgear_type": "none",
            "headgear_rgb": [69, 77, 64],
            "rank_metal": "gold",
            "rank_rgb": [224, 184, 58],
        },
    ),
    FactionDef(
        code="CN",
        faction_id="china",
        faction_name="China",
        existing_portrait_key="/Game/UI/Portraits/CN_leader0",
        flag_commons_titles=("File:Flag of the People's Republic of China.svg",),
        flag_wiki_pages=("Flag_of_the_People%27s_Republic_of_China",),
        leader_name="Gen. Zhang Shengmin",
        leader_title="CMC Vice Chairman",
        uniform_desc="PLA Type 07/21 dark pine-green general dress uniform, white shirt, green tie, gold 3-star shoulder boards",
        wiki_candidates=(("en", "Zhang_Shengmin"), ("zh", "张升民")),
        commons_queries=("Zhang Shengmin",),
        palette={
            "coat_rgb": [38, 61, 46],
            "shirt_rgb": [218, 222, 224],
            "tie_rgb": [32, 52, 40],
            "skin_rgb": [210, 172, 138],
            "hair_beard_rgb": [42, 42, 44],
            "beard_style": "clean_shaven",
            "headgear_type": "none",
            "headgear_rgb": [38, 61, 46],
            "rank_metal": "gold",
            "rank_rgb": [224, 186, 60],
        },
    ),
    FactionDef(
        code="KP",
        faction_id="north_korea",
        faction_name="North Korea",
        existing_portrait_key="/Game/UI/Portraits/KP_leader0",
        flag_commons_titles=("File:Flag of North Korea.svg",),
        flag_wiki_pages=("Flag_of_North_Korea",),
        leader_name="Vice Marshal Ri Yong-gil",
        leader_title="Chief of the General Staff, KPA",
        uniform_desc="KPA olive-khaki Vice Marshal dress tunic, white shirt, olive tie, red collar tabs, gold marshal star",
        wiki_candidates=(),  # Wikipedia only has a back-of-head side crop; use studio portrait
        commons_queries=(),
        palette={
            "coat_rgb": [104, 102, 74],
            "shirt_rgb": [214, 214, 210],
            "tie_rgb": [82, 82, 58],
            "skin_rgb": [206, 168, 136],
            "hair_beard_rgb": [76, 76, 78],
            "beard_style": "clean_shaven",
            "headgear_type": "none",
            "headgear_rgb": [104, 102, 74],
            "rank_metal": "gold",
            "rank_rgb": [224, 184, 58],
        },
    ),
    FactionDef(
        code="IN",
        faction_id="india",
        faction_name="India",
        existing_portrait_key="/Game/UI/Portraits/IN_leader0",
        flag_commons_titles=("File:Flag of India.svg",),
        flag_wiki_pages=("Flag_of_India",),
        leader_name="Gen. N. S. Raja Subramani",
        leader_title="Chief of Defence Staff",
        uniform_desc="Indian Army olive-green CDS dress tunic, khaki/white shirt, dark tie, maroon/crimson gorget patches, gold insignia",
        wiki_candidates=(("en", "N._S._Raja_Subramani"),),
        commons_queries=("Raja Subramani", "N. S. Raja Subramani", "N S Raja Subramani"),
        palette={
            "coat_rgb": [74, 88, 54],
            "shirt_rgb": [172, 174, 146],
            "tie_rgb": [46, 54, 34],
            "skin_rgb": [158, 112, 82],
            "hair_beard_rgb": [146, 146, 148],
            "beard_style": "mustache",
            "headgear_type": "none",
            "headgear_rgb": [74, 88, 54],
            "rank_metal": "gold",
            "rank_rgb": [222, 184, 60],
        },
    ),
    FactionDef(
        code="JP",
        faction_id="japan",
        faction_name="Japan",
        existing_portrait_key="/Game/UI/Portraits/JP_leader0",
        flag_commons_titles=("File:Flag of Japan.svg",),
        flag_wiki_pages=("Flag_of_Japan",),
        leader_name="Gen. Hiroaki Uchikura",
        leader_title="Chief of Staff, Joint Staff",
        uniform_desc="JASDF dark navy-blue service dress uniform, white shirt, navy tie, gold rank stripes",
        wiki_candidates=(("en", "Hiroaki_Uchikura"), ("ja", "内倉浩昭")),
        commons_queries=("Hiroaki Uchikura", "Uchikura Hiroaki"),
        palette={
            "coat_rgb": [22, 31, 54],
            "shirt_rgb": [224, 226, 230],
            "tie_rgb": [18, 24, 44],
            "skin_rgb": [210, 174, 144],
            "hair_beard_rgb": [54, 54, 58],
            "beard_style": "clean_shaven",
            "headgear_type": "none",
            "headgear_rgb": [22, 31, 54],
            "rank_metal": "gold",
            "rank_rgb": [224, 186, 62],
        },
    ),
    FactionDef(
        code="KR",
        faction_id="south_korea",
        faction_name="South Korea",
        existing_portrait_key="/Game/UI/Portraits/KR_minister1",
        flag_commons_titles=("File:Flag of South Korea.svg",),
        flag_wiki_pages=("Flag_of_South_Korea",),
        leader_name="Gen. Kim Gyu-ha",
        leader_title="Chairman, Joint Chiefs of Staff",
        uniform_desc="ROK Army dark pine-green dress coat, light olive-grey shirt, dark green tie, 4 silver stars",
        wiki_candidates=(("en", "Kim_Gyu-ha"), ("ko", "김규하")),
        commons_queries=(),  # Avoid unrelated DVIDS chaplain matches
        palette={
            "coat_rgb": [36, 56, 44],
            "shirt_rgb": [194, 202, 194],
            "tie_rgb": [26, 42, 34],
            "skin_rgb": [210, 172, 142],
            "hair_beard_rgb": [58, 58, 62],
            "beard_style": "clean_shaven",
            "headgear_type": "none",
            "headgear_rgb": [36, 56, 44],
            "rank_metal": "silver",
            "rank_rgb": [220, 224, 228],
        },
    ),
    FactionDef(
        code="PK",
        faction_id="pakistan",
        faction_name="Pakistan",
        existing_portrait_key="/Game/UI/Portraits/PK_minister3",
        flag_commons_titles=("File:Flag of Pakistan.svg",),
        flag_wiki_pages=("Flag_of_Pakistan",),
        leader_name="Field Marshal Syed Asim Munir",
        leader_title="Chief of Army Staff & Defence Forces",
        uniform_desc="Pakistan Army olive-khaki service dress tunic, khaki shirt, khaki/green tie, red gorget patches, gold crossed swords/baton",
        wiki_candidates=(("en", "Asim_Munir"),),
        commons_queries=("Asim Munir",),
        palette={
            "coat_rgb": [108, 102, 72],
            "shirt_rgb": [174, 166, 128],
            "tie_rgb": [62, 68, 46],
            "skin_rgb": [182, 138, 104],
            "hair_beard_rgb": [92, 92, 94],
            "beard_style": "mustache",
            "headgear_type": "none",
            "headgear_rgb": [108, 102, 72],
            "rank_metal": "gold",
            "rank_rgb": [224, 186, 62],
        },
    ),
    FactionDef(
        code="IR",
        faction_id="iran",
        faction_name="Iran / Karbala Vanguard",
        existing_portrait_key="/Game/UI/Portraits/IR_leader0",
        flag_commons_titles=("File:Flag of Iran.svg",),
        flag_wiki_pages=("Flag_of_Iran",),
        leader_name="Maj. Gen. Ali Abdollahi",
        leader_title="Chief of the General Staff",
        uniform_desc="Iranian Armed Forces / IRGC olive-green general service uniform, closed collar, grey beard",
        wiki_candidates=(("en", "Ali_Abdollahi"), ("fa", "علی_عبداللهی"), ("en", "Ali_Abdollahi_Aliabadi")),
        commons_queries=("Ali Abdollahi", "علی عبداللهی"),
        palette={
            "coat_rgb": [68, 79, 52],
            "shirt_rgb": [82, 92, 64],
            "tie_rgb": [56, 66, 42],
            "skin_rgb": [194, 152, 122],
            "hair_beard_rgb": [162, 162, 164],
            "beard_style": "trimmed_beard",
            "headgear_type": "none",
            "headgear_rgb": [68, 79, 52],
            "rank_metal": "gold",
            "rank_rgb": [216, 178, 58],
        },
    ),
    FactionDef(
        code="SA",
        faction_id="saudi_arabia",
        faction_name="Saudi Arabia",
        existing_portrait_key="/Game/UI/Portraits/SA_leader0",
        flag_commons_titles=("File:Flag of Saudi Arabia.svg",),
        flag_wiki_pages=("Flag_of_Saudi_Arabia",),
        leader_name="Gen. Fayyadh Al-Ruwaili",
        leader_title="Chief of the General Staff",
        uniform_desc="Saudi Armed Forces olive/khaki military dress uniform with red-and-white shemagh/ghutra or peaked cap, gold rank",
        wiki_candidates=(("en", "Fayyadh_Al-Ruwaili"), ("ar", "فياض_الرويلي"), ("en", "Fayyad_Al-Ruwaili")),
        commons_queries=("Fayyadh Al-Ruwaili", "Fayyad Al-Ruwaili", "Fayyadh bin Hamed Al-Ruwaili"),
        palette={
            "coat_rgb": [96, 94, 68],
            "shirt_rgb": [172, 166, 134],
            "tie_rgb": [64, 62, 46],
            "skin_rgb": [186, 140, 108],
            "hair_beard_rgb": [128, 128, 130],
            "beard_style": "gulf_beard",
            "headgear_type": "red_white_ghutra",
            "headgear_rgb": [218, 214, 206],
            "rank_metal": "gold",
            "rank_rgb": [224, 186, 60],
        },
    ),
    FactionDef(
        code="AE",
        faction_id="uae",
        faction_name="United Arab Emirates",
        existing_portrait_key="/Game/UI/Portraits/AE_leader0",
        flag_commons_titles=("File:Flag of the United Arab Emirates.svg",),
        flag_wiki_pages=("Flag_of_the_United_Arab_Emirates",),
        leader_name="Lt. Gen. Issa Saif Al Mazrouei",
        leader_title="Chief of Staff, Armed Forces",
        uniform_desc="UAE Armed Forces khaki-olive service dress uniform, peaked cap or white ghutra, trimmed gulf beard",
        wiki_candidates=(("en", "Issa_Saif_Al_Mazrouei"), ("ar", "عيسى_سيف_بن_عبيد_المزروعي"), ("en", "Eisa_Al_Mazrouei")),
        commons_queries=("Issa Saif Al Mazrouei", "Eisa Al Mazrouei", "Al Mazrouei UAE"),
        portrait_commons_titles=(
            "File:Lieutenant General Engineer Issa Al Mazrouei (Eisa Saif Mohammed Al Mazrouei), Chief of Staff, United Arab Emirates (الإمارات العربية المتحدة) Armed Forces in 2024 (cropped).jpg",
        ),
        palette={
            "coat_rgb": [112, 104, 78],
            "shirt_rgb": [184, 176, 146],
            "tie_rgb": [72, 68, 52],
            "skin_rgb": [182, 136, 104],
            "hair_beard_rgb": [62, 60, 58],
            "beard_style": "gulf_beard",
            "headgear_type": "peaked_cap",
            "headgear_rgb": [108, 100, 74],
            "rank_metal": "gold",
            "rank_rgb": [224, 186, 62],
        },
    ),
    FactionDef(
        code="TR",
        faction_id="turkey",
        faction_name="Turkey",
        existing_portrait_key="/Game/UI/Portraits/TR_leader0",
        flag_commons_titles=("File:Flag of Turkey.svg",),
        flag_wiki_pages=("Flag_of_Turkey",),
        leader_name="Gen. Selçuk Bayraktaroğlu",
        leader_title="Chief of the General Staff",
        uniform_desc="Turkish Land Forces olive-green service dress coat, white shirt, olive tie, crimson collar tabs, gold 4-star",
        wiki_candidates=(),
        commons_queries=("Selçuk Bayraktaroğlu 3 Haziran 2021", "Selçuk Bayraktaroğlu"),
        palette={
            "coat_rgb": [66, 79, 54],
            "shirt_rgb": [214, 218, 216],
            "tie_rgb": [54, 66, 44],
            "skin_rgb": [204, 164, 138],
            "hair_beard_rgb": [142, 142, 146],
            "beard_style": "clean_shaven",
            "headgear_type": "none",
            "headgear_rgb": [66, 79, 54],
            "rank_metal": "gold",
            "rank_rgb": [224, 186, 60],
        },
    ),
    FactionDef(
        code="EG",
        faction_id="egypt",
        faction_name="Egypt",
        existing_portrait_key="/Game/UI/Portraits/EG_leader0",
        flag_commons_titles=("File:Flag of Egypt.svg",),
        flag_wiki_pages=("Flag_of_Egypt",),
        leader_name="Lt. Gen. Ahmed Khalifa",
        leader_title="Chief of Staff, Armed Forces",
        uniform_desc="Egyptian Armed Forces olive-green dress tunic, light khaki shirt, dark tie, red gorget patches, gold eagle/stars",
        wiki_candidates=(("en", "Ahmed_Khalifa_(general)"), ("en", "Ahmed_Fathy_Khalifa"), ("ar", "أحمد_فتحي_خليفة")),
        commons_queries=("Ahmed Khalifa Egypt", "Ahmed Fathy Khalifa"),
        palette={
            "coat_rgb": [68, 76, 52],
            "shirt_rgb": [182, 178, 152],
            "tie_rgb": [42, 46, 34],
            "skin_rgb": [184, 140, 108],
            "hair_beard_rgb": [96, 96, 98],
            "beard_style": "clean_shaven",
            "headgear_type": "none",
            "headgear_rgb": [68, 76, 52],
            "rank_metal": "gold",
            "rank_rgb": [224, 186, 60],
        },
    ),
    FactionDef(
        code="RS",
        faction_id="hezbollah",
        faction_name="Hezbollah",
        existing_portrait_key="/Game/UI/Portraits/RS_leader0",
        flag_commons_titles=(),
        flag_enwiki_titles=("File:Flag of Hezbollah.svg",),
        flag_wiki_pages=("Flag_of_Hezbollah",),
        leader_name="Bilal Abu Issa",
        leader_title="Chief of Staff, Hezbollah",
        uniform_desc="Olive military field commander jacket, closed dark collar, neatly trimmed dark/salt-and-pepper beard",
        wiki_candidates=(("en", "Bilal_Abu_Issa"), ("ar", "بلال_أبو_عيسى")),
        commons_queries=("Bilal Abu Issa",),
        palette={
            "coat_rgb": [62, 70, 46],
            "shirt_rgb": [48, 54, 38],
            "tie_rgb": [48, 54, 38],
            "skin_rgb": [192, 150, 120],
            "hair_beard_rgb": [72, 70, 68],
            "beard_style": "trimmed_beard",
            "headgear_type": "none",
            "headgear_rgb": [62, 70, 46],
            "rank_metal": "gold",
            "rank_rgb": [196, 168, 68],
        },
    ),
    FactionDef(
        code="DW",
        faction_id="houthis",
        faction_name="Houthis (Ansarallah)",
        existing_portrait_key="/Game/UI/Portraits/DW_leader0",
        flag_commons_titles=(
            "File:Slogan of the Houthi Movement.svg",
            "File:Flag of The Houthis of Yemen.png",
            "File:Huthi-Flagge.svg",
        ),
        flag_wiki_pages=("Sarkha",),
        leader_name="Maj. Gen. Youssef Hassan al-Madani",
        leader_title="Chief of General Staff, Ansarallah",
        uniform_desc="Yemeni military general olive-khaki dress uniform, shoulder boards with gold stars, dark full trimmed beard",
        wiki_candidates=(("en", "Youssef_al-Madani"), ("en", "Youssef_Hassan_al-Madani"), ("ar", "يوسف_حسن_المداني")),
        commons_queries=("Youssef al-Madani", "Youssef Hassan al-Madani"),
        palette={
            "coat_rgb": [92, 88, 60],
            "shirt_rgb": [168, 162, 126],
            "tie_rgb": [58, 56, 38],
            "skin_rgb": [176, 132, 100],
            "hair_beard_rgb": [42, 40, 38],
            "beard_style": "trimmed_beard",
            "headgear_type": "none",
            "headgear_rgb": [92, 88, 60],
            "rank_metal": "gold",
            "rank_rgb": [218, 180, 58],
        },
    ),
    FactionDef(
        code="RV",
        faction_id="kataib_hezbollah",
        faction_name="Kataib Hezbollah",
        existing_portrait_key="/Game/UI/Portraits/RV_leader0",
        flag_commons_titles=(),
        flag_arwiki_titles=("File:Kata'ib Hezbollah flag.svg",),
        flag_wiki_pages=(),
        leader_name="Ahmad al-Hamidawi",
        leader_title="Commander-in-Chief, Kataib Hezbollah",
        uniform_desc="Iraqi PMF olive-drab military field uniform, black-and-white keffiyeh scarf at collar, dark beard",
        wiki_candidates=(("en", "Ahmad_al-Hamidawi"), ("en", "Abu_Hussein_al-Hamidawi"), ("ar", "أحمد_الحميداوي")),
        commons_queries=("Ahmad al-Hamidawi", "Abu Hussein al-Hamidawi"),
        palette={
            "coat_rgb": [66, 74, 48],
            "shirt_rgb": [52, 58, 40],
            "tie_rgb": [36, 38, 34],
            "skin_rgb": [186, 144, 112],
            "hair_beard_rgb": [48, 46, 44],
            "beard_style": "trimmed_beard",
            "headgear_type": "none",
            "headgear_rgb": [66, 74, 48],
            "rank_metal": "gold",
            "rank_rgb": [204, 172, 64],
        },
    ),
    FactionDef(
        code="OB",
        faction_id="palestine_brigade",
        faction_name="Palestine Islamic Brigade",
        existing_portrait_key="/Game/UI/Portraits/OB_leader0",
        flag_commons_titles=(
            "File:Flag of Hamas.svg",
            "File:Hamas flag.svg",
        ),
        flag_wiki_pages=("Hamas",),
        leader_name="Mohammed Awda",
        leader_title="Chief of Staff, Al-Qassam Brigades",
        uniform_desc="Dark-green/olive tactical military commander uniform, green commander shoulder/collar insignia, trimmed dark beard",
        wiki_candidates=(("en", "Mohammed_Awda"), ("ar", "محمد_عودة")),
        commons_queries=("Mohammed Awda",),
        palette={
            "coat_rgb": [44, 66, 44],
            "shirt_rgb": [38, 52, 38],
            "tie_rgb": [30, 44, 30],
            "skin_rgb": [190, 148, 118],
            "hair_beard_rgb": [52, 50, 48],
            "beard_style": "trimmed_beard",
            "headgear_type": "none",
            "headgear_rgb": [32, 92, 46],
            "rank_metal": "gold",
            "rank_rgb": [208, 176, 66],
        },
    ),
]


def http_get_bytes(url: str, timeout: int = 20) -> bytes:
    last_err: Optional[Exception] = None
    for attempt in range(5):
        if attempt > 0:
            time.sleep(1.5 * (2 ** (attempt - 1)))
        else:
            time.sleep(0.35)
        try:
            req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                return resp.read()
        except urllib.error.HTTPError as e:
            last_err = e
            if e.code in (429, 502, 503, 504):
                continue
            raise
        except Exception as e:
            last_err = e
            continue
    assert last_err is not None
    raise last_err


def http_get_json(url: str, timeout: int = 15) -> Dict[str, Any]:
    raw = http_get_bytes(url, timeout=timeout)
    return json.loads(raw.decode("utf-8"))


def wiki_file_imageinfo(host: str, file_title: str, width: int = 1024) -> Optional[Dict[str, Any]]:
    params = {
        "action": "query",
        "titles": file_title,
        "prop": "imageinfo",
        "iiprop": "url|size|mime",
        "iiurlwidth": str(width),
        "format": "json",
    }
    url = f"https://{host}/w/api.php?" + urllib.parse.urlencode(params)
    try:
        data = http_get_json(url)
    except Exception:
        return None
    pages = data.get("query", {}).get("pages", {})
    for pid, page in pages.items():
        if str(pid).startswith("-"):
            continue
        iis = page.get("imageinfo")
        if iis:
            info = iis[0]
            info["title"] = page.get("title", file_title)
            return info
    return None


def commons_imageinfo(file_title: str, width: int = 1024) -> Optional[Dict[str, Any]]:
    return wiki_file_imageinfo("commons.wikimedia.org", file_title, width=width)


def commons_search_files(query: str, limit: int = 6) -> List[Dict[str, Any]]:
    params = {
        "action": "query",
        "list": "search",
        "srsearch": query,
        "srnamespace": "6",
        "srlimit": str(limit),
        "format": "json",
    }
    url = "https://commons.wikimedia.org/w/api.php?" + urllib.parse.urlencode(params)
    try:
        data = http_get_json(url)
    except Exception:
        return []
    results = []
    for item in data.get("query", {}).get("search", []):
        title = item.get("title")
        if not title:
            continue
        info = commons_imageinfo(title, width=1024)
        if info:
            results.append(info)
    return results


def wiki_summary_image(lang: str, title: str) -> Optional[Dict[str, Any]]:
    # Try REST summary first
    rest_url = f"https://{lang}.wikipedia.org/api/rest_v1/page/summary/" + urllib.parse.quote(title.replace(" ", "_"))
    try:
        data = http_get_json(rest_url)
        orig = data.get("originalimage") or {}
        thumb = data.get("thumbnail") or {}
        src = orig.get("source") or thumb.get("source")
        w = orig.get("width") or thumb.get("width") or 0
        h = orig.get("height") or thumb.get("height") or 0
        if src:
            return {
                "source": f"{lang}.wikipedia:{data.get('title', title)}",
                "url": src,
                "thumb_url": thumb.get("source") or src,
                "width": w,
                "height": h,
                "pageimage": data.get("title", title),
            }
    except Exception:
        pass

    # Fallback: MediaWiki action=query pageimages
    params = {
        "action": "query",
        "titles": title.replace("_", " "),
        "prop": "pageimages",
        "pithumbsize": "800",
        "piprop": "thumbnail|original|name",
        "redirects": "1",
        "format": "json",
    }
    api_url = f"https://{lang}.wikipedia.org/w/api.php?" + urllib.parse.urlencode(params)
    try:
        data = http_get_json(api_url)
        pages = data.get("query", {}).get("pages", {})
        for pid, p in pages.items():
            if str(pid).startswith("-"):
                continue
            orig = p.get("original") or {}
            thumb = p.get("thumbnail") or {}
            src = orig.get("source") or thumb.get("source")
            if src:
                return {
                    "source": f"{lang}.wikipedia:{p.get('title', title)}",
                    "url": src,
                    "thumb_url": thumb.get("source") or src,
                    "width": orig.get("width") or thumb.get("width") or 0,
                    "height": orig.get("height") or thumb.get("height") or 0,
                    "pageimage": p.get("pageimage"),
                }
    except Exception:
        pass
    return None


def wiki_page_images(lang: str, title: str) -> List[Dict[str, Any]]:
    params = {
        "action": "query",
        "titles": title.replace("_", " "),
        "prop": "images",
        "imlimit": "20",
        "redirects": "1",
        "format": "json",
    }
    api_url = f"https://{lang}.wikipedia.org/w/api.php?" + urllib.parse.urlencode(params)
    try:
        data = http_get_json(api_url)
    except Exception:
        return []
    out = []
    for p in data.get("query", {}).get("pages", {}).values():
        for im in p.get("images", []):
            t = im.get("title", "")
            if any(k in t.lower() for k in ("flag", "sarkha", "hezbollah", "hamas", "kata")):
                info = commons_imageinfo(t, width=1024)
                if info:
                    out.append(info)
    return out


def audit_legacy_flags() -> Dict[str, Any]:
    report: Dict[str, Any] = {}
    if not LEGACY_FLAGS_DIR.exists():
        return {"error": f"Missing {LEGACY_FLAGS_DIR}"}
    for f in sorted(LEGACY_FLAGS_DIR.glob("T_Flag_*.png")):
        try:
            with Image.open(f) as im:
                rgb = im.convert("RGB")
                w, h = rgb.size
                # Check if transparent corners / diamond-like icon (alpha != 255 at corners)
                has_alpha = im.mode in ("RGBA", "LA")
                corner_transparent = False
                if has_alpha:
                    alpha = im.getchannel("A")
                    corners = [alpha.getpixel((0, 0)), alpha.getpixel((w - 1, 0)), alpha.getpixel((0, h - 1)), alpha.getpixel((w - 1, h - 1))]
                    corner_transparent = any(c < 200 for c in corners)
                report[f.stem.replace("T_Flag_", "")] = {
                    "size": [w, h],
                    "mode": im.mode,
                    "bytes": f.stat().st_size,
                    "corner_transparent_diamond": corner_transparent,
                }
        except Exception as e:
            report[f.name] = {"error": str(e)}
    return report


def discover_all() -> None:
    print("=== AUDIT EXISTING FLAGS ===")
    audit = audit_legacy_flags()
    for code, info in audit.items():
        print(f"  {code}: {info}")

    print("\n=== DISCOVER FLAGS ON WIKIMEDIA COMMONS ===")
    for fac in FACTIONS:
        hit = None
        for t in fac.flag_commons_titles:
            info = commons_imageinfo(t, width=1024)
            if info and (info.get("thumburl") or info.get("url")):
                hit = info
                break
        if not hit:
            for wp in fac.flag_wiki_pages:
                imgs = wiki_page_images("en", wp)
                if imgs:
                    hit = imgs[0]
                    break
        if hit:
            print(f"  {fac.code} ({fac.faction_name}): OK -> {hit.get('title')} ({hit.get('width')}x{hit.get('height')}) {hit.get('thumburl') or hit.get('url')}")
        else:
            print(f"  {fac.code} ({fac.faction_name}): NOT FOUND")

    print("\n=== DISCOVER 22 CHIEFS OF STAFF ON WIKIPEDIA / COMMONS ===")
    for fac in FACTIONS:
        best = None
        for lang, title in fac.wiki_candidates:
            res = wiki_summary_image(lang, title)
            if res and res.get("url"):
                best = res
                break
        if not best:
            for q in fac.commons_queries:
                hits = commons_search_files(q, limit=5)
                for h in hits:
                    mime = h.get("mime", "")
                    if mime.startswith("image/") and "svg" not in mime and h.get("width", 0) >= 180:
                        best = {
                            "source": f"commons:{h.get('title')}",
                            "url": h.get("thumburl") or h.get("url"),
                            "width": h.get("width"),
                            "height": h.get("height"),
                        }
                        break
                if best:
                    break
        if best:
            print(f"  {fac.code} {fac.leader_name}: FOUND [{best['source']}] {best['width']}x{best['height']} -> {best['url']}")
        else:
            print(f"  {fac.code} {fac.leader_name}: MISSING (needs image-generator)")
        time.sleep(0.1)


def _download_image(url: str, cache_path: Path) -> Image.Image:
    if cache_path.exists() and cache_path.stat().st_size > 200:
        try:
            with Image.open(cache_path) as im:
                im.load()
                return im.copy()
        except Exception:
            cache_path.unlink(missing_ok=True)
    raw = http_get_bytes(url, timeout=25)
    with Image.open(io.BytesIO(raw)) as im:
        im.load()
        cache_path.parent.mkdir(parents=True, exist_ok=True)
        cache_path.write_bytes(raw)
        return im.copy()


def _fit_flag_to_512x320(im: Image.Image, code: str) -> Image.Image:
    """Convert any fetched flag image cleanly into a razor-sharp 512x320 RGB PNG."""
    tw, th = FLAG_SIZE
    if im.mode in ("RGBA", "LA", "P"):
        im_rgba = im.convert("RGBA")
        bg_color = (255, 255, 255, 255)
        bg = Image.new("RGBA", im_rgba.size, bg_color)
        bg.alpha_composite(im_rgba)
        rgb = bg.convert("RGB")
    else:
        rgb = im.convert("RGB")

    if code == "DW":
        # Official Ansarallah Sarkha banner: crisp white banner with green border and centered Arabic slogan
        border_col = (0, 140, 62)
        out = Image.new("RGB", (tw, th), (255, 255, 255))
        draw = ImageDraw.Draw(out)
        # Outer white margin (6px) + crisp green border (8px)
        draw.rectangle([8, 8, tw - 9, th - 9], outline=border_col, width=8)
        inner_w, inner_h = tw - 48, th - 36
        sw, sh = rgb.size
        scale = min(inner_w / sw, inner_h / sh)
        nw, nh = max(1, int(round(sw * scale))), max(1, int(round(sh * scale)))
        resized = rgb.resize((nw, nh), Image.Resampling.LANCZOS)
        out.paste(resized, ((tw - nw) // 2, (th - nh) // 2))
        return out

    sw, sh = rgb.size
    # If aspect ratio is very close to 16:10 (1.6) or standard flag ratios (1.33 to 2.0),
    # check whether stretch vs pad looks cleaner.
    # Most flags look best filling 512x320 edge-to-edge without white bars, EXCEPT square-ish or
    # bordered banners like DW (Sarkha) if extreme ratio.
    ratio = sw / max(1, sh)
    target_ratio = tw / th  # 1.6
    if 1.25 <= ratio <= 2.10:
        # Clean high-res Lanczos resize to fill 512x320 (standard game UI flag aspect)
        out = rgb.resize((tw, th), Image.Resampling.LANCZOS)
    else:
        # Letterbox/pillarbox with edge color sampling if extreme ratio
        scale = min(tw / sw, th / sh)
        nw, nh = max(1, int(round(sw * scale))), max(1, int(round(sh * scale)))
        resized = rgb.resize((nw, nh), Image.Resampling.LANCZOS)
        edge_col = rgb.getpixel((0, 0))
        out = Image.new("RGB", (tw, th), edge_col)
        out.paste(resized, ((tw - nw) // 2, (th - nh) // 2))
    return out


def build_flags() -> Dict[str, Any]:
    WAVE7_FLAGS_DIR.mkdir(parents=True, exist_ok=True)
    RAW_FLAGS_DIR.mkdir(parents=True, exist_ok=True)
    results: Dict[str, Any] = {}

    for fac in FACTIONS:
        info = None
        for t in fac.flag_enwiki_titles:
            cand = wiki_file_imageinfo("en.wikipedia.org", t, width=1024)
            if cand and (cand.get("thumburl") or cand.get("url")):
                info = cand
                break
        if not info:
            for t in fac.flag_arwiki_titles:
                cand = wiki_file_imageinfo("ar.wikipedia.org", t, width=1024)
                if cand and (cand.get("thumburl") or cand.get("url")):
                    info = cand
                    break
        if not info:
            for t in fac.flag_commons_titles:
                cand = commons_imageinfo(t, width=1024)
                if cand and (cand.get("thumburl") or cand.get("url")):
                    info = cand
                    break
        if not info:
            for wp in fac.flag_wiki_pages:
                imgs = wiki_page_images("en", wp)
                if imgs:
                    info = imgs[0]
                    break
        if not info:
            for q in (f"Flag of {fac.faction_name}", fac.faction_name + " flag"):
                hits = commons_search_files(q, limit=5)
                if hits:
                    info = hits[0]
                    break

        out_path = WAVE7_FLAGS_DIR / f"T_Flag_{fac.code}.png"
        if info:
            url = info.get("thumburl") or info.get("url")
            ext = ".png"
            raw_path = RAW_FLAGS_DIR / f"{fac.code}_{abs(hash(info.get('title', fac.code))) % 100000}{ext}"
            im = _download_image(url, raw_path)
            final_im = _fit_flag_to_512x320(im, fac.code)
            final_im.save(out_path, format="PNG", optimize=True)
            results[fac.code] = {
                "path": str(out_path),
                "source": info.get("title"),
                "url": url,
                "raw_size": list(im.size),
                "final_size": list(final_im.size),
            }
            print(f"[FLAG OK] {fac.code}: {info.get('title')} {im.size} -> {out_path.name}")
        else:
            raise RuntimeError(f"Could not find flag on Wikimedia for {fac.code} ({fac.faction_name})")
        time.sleep(0.08)

    # Render contact sheet all_22_flags_sheet.png (4 columns x 6 rows)
    render_flags_contact_sheet()
    return results


def _load_font(size: int) -> ImageFont.ImageFont:
    for candidate in (
        r"C:\Windows\Fonts\segoeui.ttf",
        r"C:\Windows\Fonts\arial.ttf",
        r"C:\Windows\Fonts\consola.ttf",
    ):
        if Path(candidate).exists():
            try:
                return ImageFont.truetype(candidate, size)
            except Exception:
                pass
    return ImageFont.load_default()


def render_flags_contact_sheet() -> Path:
    cols = 4
    rows = math.ceil(len(FACTIONS) / cols)
    cell_w, cell_h = 300, 225
    thumb_w, thumb_h = 264, 165
    pad_x, pad_y = 18, 14
    header_h = 48
    sheet_w = cols * cell_w + pad_x * 2
    sheet_h = header_h + rows * cell_h + pad_y * 2

    sheet = Image.new("RGB", (sheet_w, sheet_h), (18, 22, 28))
    draw = ImageDraw.Draw(sheet)
    f_title = _load_font(22)
    f_label = _load_font(15)
    f_sub = _load_font(12)

    draw.text((pad_x, 12), "WW3 Wave 7 — All 22 Official Real-World Flags (512x320)", fill=(235, 240, 245), font=f_title)

    for idx, fac in enumerate(FACTIONS):
        r, c = divmod(idx, cols)
        x0 = pad_x + c * cell_w
        y0 = header_h + pad_y + r * cell_h
        draw.rectangle([x0 + 4, y0 + 4, x0 + cell_w - 4, y0 + cell_h - 4], fill=(28, 34, 42), outline=(64, 74, 88), width=1)
        fp = WAVE7_FLAGS_DIR / f"T_Flag_{fac.code}.png"
        if fp.exists():
            with Image.open(fp) as im:
                th = im.convert("RGB").resize((thumb_w, thumb_h), Image.Resampling.LANCZOS)
            sheet.paste(th, (x0 + (cell_w - thumb_w) // 2, y0 + 12))
            draw.rectangle(
                [x0 + (cell_w - thumb_w) // 2, y0 + 12, x0 + (cell_w + thumb_w) // 2 - 1, y0 + 12 + thumb_h - 1],
                outline=(90, 100, 115),
                width=1,
            )
        draw.text((x0 + 16, y0 + 183), f"{fac.code} — {fac.faction_name}", fill=(240, 244, 248), font=f_label)
        draw.text((x0 + 16, y0 + 202), f"T_Flag_{fac.code}.png (512x320)", fill=(155, 170, 188), font=f_sub)

    out = WAVE7_FLAGS_DIR / "all_22_flags_sheet.png"
    sheet.save(out, format="PNG", optimize=True)
    print(f"[SHEET] Saved {out}")
    return out


def _crop_portrait_512(im: Image.Image, bias_y: float = 0.22) -> Image.Image:
    """
    Head-and-shoulders 512x512 portrait framing with subtle command-dossier vignette
    and balanced contrast/color.
    """
    rgb = im.convert("RGB")
    w, h = rgb.size
    if w >= h:
        # Landscape or square: square crop centered horizontally, slightly biased up if tall
        side = h
        left = max(0, (w - side) // 2)
        top = 0
        crop = rgb.crop((left, top, left + side, top + side))
    else:
        # Portrait (taller than wide): take square near upper-center (head & shoulders)
        side = w
        max_top = h - side
        # Bias toward upper portion so head isn't clipped and shoulders fill bottom
        top = int(round(max_top * bias_y))
        top = max(0, min(max_top, top))
        crop = rgb.crop((0, top, side, top + side))

    out = crop.resize(PORTRAIT_SIZE, Image.Resampling.LANCZOS)
    # Subtle balanced contrast & sharpness
    out = ImageEnhance.Contrast(out).enhance(1.06)
    out = ImageEnhance.Color(out).enhance(1.03)
    out = ImageEnhance.Sharpness(out).enhance(1.08)

    # Subtle command-dossier radial vignette (soft, darkens outer edges by ~22%)
    tw, th = PORTRAIT_SIZE
    vignette = Image.new("L", (tw, th), 255)
    vdraw = ImageDraw.Draw(vignette)
    # Build smooth radial gradient using concentric ellipses
    steps = 32
    for i in range(steps):
        t = i / (steps - 1)  # 0 inner -> 1 outer
        # Keep inner 65% bright, softly taper outer 35%
        val = int(255 - 58 * (t ** 2.2))
        margin_x = int((1.0 - t) * tw * 0.22)
        margin_y = int((1.0 - t) * th * 0.22)
        # Draw from outside in
    # Faster exact pixel radial mask in pure PIL: compute at 64x64 and upscale bicubic
    small = Image.new("L", (64, 64), 255)
    px = small.load()
    for yy in range(64):
        ny = (yy - 31.5) / 31.5
        for xx in range(64):
            nx = (xx - 31.5) / 31.5
            r = math.sqrt(nx * nx + ny * ny)
            att = max(0.0, (r - 0.58) / 0.84)
            px[xx, yy] = int(max(188, 255 - 66 * (att ** 1.6)))
    mask = small.resize((tw, th), Image.Resampling.BICUBIC)
    dark = Image.new("RGB", (tw, th), (12, 16, 22))
    out = Image.composite(out, dark, mask)
    return out


def fetch_or_use_generated_portraits() -> Dict[str, Any]:
    WAVE7_PORTRAITS_DIR.mkdir(parents=True, exist_ok=True)
    RAW_PORTRAITS_DIR.mkdir(parents=True, exist_ok=True)
    GENERATED_PORTRAITS_DIR.mkdir(parents=True, exist_ok=True)

    manifest_entries: List[Dict[str, Any]] = []
    missing: List[str] = []

    for fac in FACTIONS:
        gen_cand = GENERATED_PORTRAITS_DIR / f"{fac.code}_generated.png"
        out_path = WAVE7_PORTRAITS_DIR / f"{fac.code}_leader0.png"

        fetched = None
        for t in fac.portrait_commons_titles:
            h = commons_imageinfo(t, width=1024)
            if h and (h.get("thumburl") or h.get("url")) and h.get("width", 0) >= 180:
                fetched = {
                    "source": f"commons:{h.get('title')}",
                    "url": h.get("thumburl") or h.get("url"),
                    "width": h.get("width"),
                    "height": h.get("height"),
                }
                break
        if not fetched:
            for lang, title in fac.wiki_candidates:
                res = wiki_summary_image(lang, title)
                if res and res.get("url") and (res.get("width", 0) == 0 or res.get("width", 0) >= 180):
                    fetched = res
                    break
        if not fetched:
            for q in fac.commons_queries:
                hits = commons_search_files(q, limit=5)
                for h in hits:
                    mime = h.get("mime", "")
                    if mime.startswith("image/") and "svg" not in mime and h.get("width", 0) >= 180:
                        fetched = {
                            "source": f"commons:{h.get('title')}",
                            "url": h.get("thumburl") or h.get("url"),
                            "width": h.get("width"),
                            "height": h.get("height"),
                        }
                        break
                if fetched:
                    break

        source_type = "missing"
        source_detail = None
        raw_size = None

        if fetched:
            url = fetched["url"]
            # Prefer a reasonable size (>=512px) if Wikimedia thumb URL can be used
            raw_path = RAW_PORTRAITS_DIR / f"{fac.code}_raw_{abs(hash(url)) % 100000}.img"
            try:
                im = _download_image(url, raw_path)
                if min(im.size) < 180:
                    raise ValueError(f"Image too small: {im.size}")
                if min(im.size) < 512:
                    im = im.filter(ImageFilter.SMOOTH_MORE)
                final_im = _crop_portrait_512(im, bias_y=fac.portrait_bias_y)
                final_im.save(out_path, format="PNG", optimize=True)
                source_type = "wikimedia_official"
                source_detail = {"source": fetched["source"], "url": url}
                raw_size = list(im.size)
                print(f"[PORTRAIT REAL] {fac.code} ({fac.leader_name}): {fetched['source']} {im.size} -> {out_path.name}")
            except Exception as e:
                print(f"[PORTRAIT WARN] {fac.code} download/check failed ({e})")
                fetched = None

        if not fetched and gen_cand.exists():
            with Image.open(gen_cand) as gim:
                final_im = _crop_portrait_512(gim, bias_y=0.15)
            final_im.save(out_path, format="PNG", optimize=True)
            source_type = "ai_generated_studio"
            source_detail = {"source": str(gen_cand)}
            raw_size = list(gim.size)
            print(f"[PORTRAIT GEN]  {fac.code} ({fac.leader_name}): {gen_cand.name} -> {out_path.name}")

        if source_type == "missing":
            missing.append(fac.code)
            print(f"[PORTRAIT MISS] {fac.code} ({fac.leader_name}): no Wikimedia image >=180px and no {gen_cand.name}")

        manifest_entries.append({
            "code": fac.code,
            "faction_id": fac.faction_id,
            "faction_name": fac.faction_name,
            "leader_name": fac.leader_name,
            "leader_title": fac.leader_title,
            "uniform_description": fac.uniform_desc,
            "standardized_filename": f"{fac.code}_leader0.png",
            "standardized_path": str(out_path),
            "existing_game_texture_key": fac.existing_portrait_key,
            "existing_game_filename": Path(fac.existing_portrait_key).name + ".png",
            "source_type": source_type,
            "source_detail": source_detail,
            "raw_size": raw_size,
            "final_size": [512, 512] if out_path.exists() else None,
            "uniform_palette": fac.palette,
        })
        time.sleep(0.08)

    manifest = {
        "schema": "ww3_wave7_chiefs_of_staff_portraits_v1",
        "generated_at_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "total_factions": len(FACTIONS),
        "real_official_count": sum(1 for e in manifest_entries if e["source_type"] == "wikimedia_official"),
        "generated_studio_count": sum(1 for e in manifest_entries if e["source_type"] == "ai_generated_studio"),
        "missing_codes": missing,
        "portraits": manifest_entries,
    }
    manifest_path = WAVE7_PORTRAITS_DIR / "portraits_manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"[MANIFEST] Saved {manifest_path} (missing={missing})")

    render_portraits_contact_sheet()
    return manifest


def render_portraits_contact_sheet() -> Path:
    cols = 4
    rows = math.ceil(len(FACTIONS) / cols)
    cell_w, cell_h = 280, 316
    thumb_sz = 236
    pad_x, pad_y = 18, 14
    header_h = 48
    sheet_w = cols * cell_w + pad_x * 2
    sheet_h = header_h + rows * cell_h + pad_y * 2

    sheet = Image.new("RGB", (sheet_w, sheet_h), (16, 20, 26))
    draw = ImageDraw.Draw(sheet)
    f_title = _load_font(22)
    f_label = _load_font(15)
    f_sub = _load_font(12)

    draw.text((pad_x, 12), "WW3 Wave 7 — All 22 Chiefs of Staff Portraits (512x512)", fill=(235, 240, 245), font=f_title)

    for idx, fac in enumerate(FACTIONS):
        r, c = divmod(idx, cols)
        x0 = pad_x + c * cell_w
        y0 = header_h + pad_y + r * cell_h
        draw.rectangle([x0 + 4, y0 + 4, x0 + cell_w - 4, y0 + cell_h - 4], fill=(26, 31, 39), outline=(62, 72, 86), width=1)
        pp = WAVE7_PORTRAITS_DIR / f"{fac.code}_leader0.png"
        if pp.exists():
            with Image.open(pp) as im:
                th = im.convert("RGB").resize((thumb_sz, thumb_sz), Image.Resampling.LANCZOS)
            sheet.paste(th, (x0 + (cell_w - thumb_sz) // 2, y0 + 12))
            draw.rectangle(
                [x0 + (cell_w - thumb_sz) // 2, y0 + 12, x0 + (cell_w + thumb_sz) // 2 - 1, y0 + 12 + thumb_sz - 1],
                outline=(88, 98, 114),
                width=1,
            )
        else:
            draw.rectangle(
                [x0 + (cell_w - thumb_sz) // 2, y0 + 12, x0 + (cell_w + thumb_sz) // 2 - 1, y0 + 12 + thumb_sz - 1],
                fill=(45, 25, 25),
                outline=(180, 60, 60),
                width=2,
            )
        name_txt = f"{fac.code} — {fac.leader_name}"
        if len(name_txt) > 31:
            name_txt = name_txt[:30] + "…"
        draw.text((x0 + 14, y0 + 256), name_txt, fill=(242, 246, 250), font=f_label)
        draw.text((x0 + 14, y0 + 276), fac.leader_title[:36], fill=(155, 170, 188), font=f_sub)
        draw.text((x0 + 14, y0 + 292), f"{fac.code}_leader0.png", fill=(115, 130, 148), font=f_sub)

    out = WAVE7_PORTRAITS_DIR / "all_22_leaders_sheet.png"
    sheet.save(out, format="PNG", optimize=True)
    print(f"[SHEET] Saved {out}")
    return out


def main() -> None:
    parser = argparse.ArgumentParser(description="Build Wave 7 22 flags and 22 Chiefs of Staff portraits.")
    parser.add_argument("--discover", action="store_true", help="Audit legacy flags and probe Wikipedia/Commons URLs.")
    parser.add_argument("--flags", action="store_true", help="Build all 22 512x320 flags + contact sheet.")
    parser.add_argument("--portraits", action="store_true", help="Build all 22 512x512 portraits + manifest + sheet.")
    parser.add_argument("--all", action="store_true", help="Run flags and portraits build.")
    args = parser.parse_args()

    if args.discover:
        discover_all()
        return
    if args.all or args.flags:
        build_flags()
    if args.all or args.portraits:
        fetch_or_use_generated_portraits()
    if not (args.discover or args.flags or args.portraits or args.all):
        parser.print_help()


if __name__ == "__main__":
    main()
