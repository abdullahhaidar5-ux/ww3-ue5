#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Real-World AWS Terrarium DEM + OpenStreetMap Overpass Map Pipeline
===================================================================================
Generates:
  1. 12 real-DEM sculpted terrain GLBs (56000x44000 cm UE scale, flat bases at (-11000,0)
     and (+11000,0), graded road corridors, water channels ONLY for has_water archetypes,
     metric 240 cm UV0 + vertex color splat weights) in:
       C:\\WW3_Build\\_Staging\\Converted\\Terrains\\SM_WW3_Terrain_<archetype>.glb
  2. Real-world OSM layout JSONs for ALL 60 manifest maps + 40 PagesMaps (98 unique IDs) in:
       C:\\WW3_Worktrees\\c1-maps\\Content\\Data\\Maps\\<map_id>_osm.json
  3. Unique 512x512 topographic+satellite-style Minimap PNGs for EVERY map in:
       C:\\WW3_Build\\_Staging\\Converted\\Minimaps\\T_Minimap_<map_id>.png

Run via Blender Python (recommended, exports terrains via Blender):
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background --python ^
      Tools\\ww3_asset_pipeline\\build_realworld_osm_dem_maps.py

Or standalone / UE Python (uses pure-stdlib GLB writer if bpy is absent).
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
import struct
import sys
import time
import urllib.parse
import urllib.request
import zlib
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence, Tuple

import numpy as np

# ------------------------------------------------------------------------------
# Paths & Constants
# ------------------------------------------------------------------------------
REPO_ROOT = Path(__file__).resolve().parents[2]
MANIFEST_PATH = REPO_ROOT / "Content" / "Data" / "ww3_spec_manifest.json"
CPP_PAGES_PATH = REPO_ROOT / "Source" / "WW3" / "WW3Phase3And4Systems.cpp"
OUT_MAPS_DIR = REPO_ROOT / "Content" / "Data" / "Maps"

CACHE_DIR = Path(r"C:\WW3_Build\_Staging\Maps_OSM_DEM\cache")
OUT_TERRAINS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Terrains")
OUT_MINIMAPS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Minimaps")

SPAN_X_CM = 56000.0
SPAN_Y_CM = 44000.0
GRID_NX = 221
GRID_NY = 177
METRIC_UV_SCALE_CM = 240.0
MINIMAP_SIZE = 512
MINIMAP_EXTENT_CM = 36000.0

ARCH_KEYS: Tuple[str, ...] = (
    "urban_midrise",
    "suburb_house",
    "village_villa",
    "industrial_depot",
    "landmark_tower",
    "landmark_mosque",
    "landmark_cathedral",
    "landmark_port_crane",
    "landmark_fortress",
)

# ------------------------------------------------------------------------------
# 12 Terrain Archetypes: (lat, lon, zoom, bbox_km, has_water, relief_min_cm, relief_max_cm, channel_half_w_cm)
# ------------------------------------------------------------------------------
TERRAIN_ARCHETYPES: Dict[str, Dict[str, Any]] = {
    "HormuzStrait": {
        "lat": 26.85, "lon": 56.35, "z": 10, "bbox_km": 28.0,
        "has_water": True, "min_cm": 35.0, "max_cm": 440.0, "channel_hw": 2050.0,
        "channel_depth": -235.0, "base_z": 42.0, "channel_mode": "strait",
    },
    "FuldaGap": {
        "lat": 50.62, "lon": 9.72, "z": 10, "bbox_km": 24.0,
        "has_water": False, "min_cm": 28.0, "max_cm": 360.0, "channel_hw": 0.0,
        "channel_depth": 0.0, "base_z": 36.0, "channel_mode": "none",
    },
    "SalangPass": {
        "lat": 35.31, "lon": 69.04, "z": 10, "bbox_km": 22.0,
        "has_water": False, "min_cm": 45.0, "max_cm": 680.0, "channel_hw": 0.0,
        "channel_depth": 0.0, "base_z": 58.0, "channel_mode": "none",
    },
    "TaiwanStrait": {
        "lat": 25.16, "lon": 121.42, "z": 10, "bbox_km": 26.0,
        "has_water": True, "min_cm": 32.0, "max_cm": 430.0, "channel_hw": 2150.0,
        "channel_depth": -250.0, "base_z": 40.0, "channel_mode": "strait",
    },
    "DniproUrban": {
        "lat": 48.47, "lon": 35.05, "z": 10, "bbox_km": 22.0,
        "has_water": True, "min_cm": 30.0, "max_cm": 210.0, "channel_hw": 1750.0,
        "channel_depth": -210.0, "base_z": 38.0, "channel_mode": "river",
    },
    "CrimeaIsthmus": {
        "lat": 46.15, "lon": 33.68, "z": 10, "bbox_km": 24.0,
        "has_water": True, "min_cm": 26.0, "max_cm": 230.0, "channel_hw": 1650.0,
        "channel_depth": -195.0, "base_z": 34.0, "channel_mode": "strait",
    },
    "KoreanDMZ": {
        "lat": 38.22, "lon": 127.22, "z": 10, "bbox_km": 22.0,
        "has_water": False, "min_cm": 32.0, "max_cm": 540.0, "channel_hw": 0.0,
        "channel_depth": 0.0, "base_z": 44.0, "channel_mode": "none",
    },
    "SuezCanal": {
        "lat": 30.59, "lon": 32.28, "z": 10, "bbox_km": 22.0,
        "has_water": True, "min_cm": 26.0, "max_cm": 220.0, "channel_hw": 1450.0,
        "channel_depth": -215.0, "base_z": 35.0, "channel_mode": "canal",
    },
    "SuwalkiGap": {
        "lat": 54.15, "lon": 23.18, "z": 10, "bbox_km": 24.0,
        "has_water": False, "min_cm": 26.0, "max_cm": 290.0, "channel_hw": 0.0,
        "channel_depth": 0.0, "base_z": 34.0, "channel_mode": "none",
    },
    "PanamaLocks": {
        "lat": 9.00, "lon": -79.59, "z": 11, "bbox_km": 16.0,
        "has_water": True, "min_cm": 30.0, "max_cm": 340.0, "channel_hw": 1550.0,
        "channel_depth": -220.0, "base_z": 40.0, "channel_mode": "canal",
    },
    "GibraltarRock": {
        "lat": 36.14, "lon": -5.35, "z": 11, "bbox_km": 14.0,
        "has_water": True, "min_cm": 34.0, "max_cm": 580.0, "channel_hw": 1950.0,
        "channel_depth": -245.0, "base_z": 42.0, "channel_mode": "strait",
    },
    "AlpineMountain": {
        "lat": 42.55, "lon": 44.45, "z": 10, "bbox_km": 22.0,
        "has_water": False, "min_cm": 40.0, "max_cm": 650.0, "channel_hw": 0.0,
        "channel_depth": 0.0, "base_z": 52.0, "channel_mode": "none",
    },
}

# ------------------------------------------------------------------------------
# Real-World Region Catalog (Overpass Query Targets + Curated Local Names/Roads)
# ------------------------------------------------------------------------------
REGIONS: Dict[str, Dict[str, Any]] = {
    "hormuz": {
        "lat": 27.18, "lon": 56.27, "query_osm": True,
        "places": ["Bandar Abbas", "Qeshm", "Hormoz", "Minab", "Khamir", "Suroo", "Golshahr", "Nakhl-e Nakhoda"],
        "roads": ["Shahid Rajaee Highway", "Bandar-Minab Coastal Rd", "Qeshm Bridge Causeway", "Gulf Corniche Blvd"],
        "landmarks": ["Portuguese Castle", "Shahid Rajaee Container Terminal", "Bandar Abbas Grand Mosque"],
        "landmark_meshes": ["landmark_port_crane", "landmark_mosque", "landmark_fortress"],
        "civil_meshes": ["village_villa", "urban_midrise", "industrial_depot"],
    },
    "fulda": {
        "lat": 50.55, "lon": 9.68, "query_osm": True,
        "places": ["Fulda", "Bad Hersfeld", "Alsfeld", "Schlitz", "Hünfeld", "Lauterbach", "Petersberg", "Künzell"],
        "roads": ["A7 Autobahn", "B27 Fulda Valley Rd", "B454 Vogelsberg Rd", "L3143 Ridge Route"],
        "landmarks": ["Fulda Cathedral", "Schloss Fasanerie", "Point Alpha Watchtower"],
        "landmark_meshes": ["landmark_cathedral", "landmark_fortress"],
        "civil_meshes": ["suburb_house", "urban_midrise", "industrial_depot"],
    },
    "dnipro": {
        "lat": 48.46, "lon": 35.04, "query_osm": True,
        "places": ["Dnipro", "Amur-Nyzhnodniprovskyi", "Sobornyi", "Novokodakskyi", "Shevchenkivskyi", "Pidhorodne", "Slobozhanske", "Monastyrskyi Island"],
        "roads": ["Central Bridge Ave", "Naberezhna Peremohy", "Slobozhanskyi Prospekt", "Kaidatskyi Bridge Rd"],
        "landmarks": ["Dnipro River Port", "Transfiguration Cathedral", "Parus Towers"],
        "landmark_meshes": ["landmark_tower", "landmark_port_crane", "landmark_cathedral"],
        "civil_meshes": ["urban_midrise", "suburb_house", "industrial_depot"],
    },
    "gaza": {
        "lat": 31.50, "lon": 34.47, "query_osm": True,
        "places": ["Al-Rimal", "Shuja'iyya", "Jabalia", "Beit Hanoun", "Tal al-Hawa", "Al-Shati", "Zeitoun", "Deir al-Balah"],
        "roads": ["Salah al-Din Road", "Al-Rashid Coastal Rd", "Omar al-Mukhtar St", "Al-Jalaa Avenue"],
        "landmarks": ["Great Omari Mosque", "Gaza Harbour Pier", "Qasr al-Basha"],
        "landmark_meshes": ["landmark_mosque", "landmark_tower"],
        "civil_meshes": ["urban_midrise", "village_villa", "industrial_depot"],
    },
    "aleppo": {
        "lat": 36.20, "lon": 37.16, "query_osm": True,
        "places": ["Al-Jdaydeh", "Aziziyah", "Salahaddin", "Al-Firdaws", "Suleymaniyah", "Hanano", "Al-Midan", "Al-Sabil"],
        "roads": ["Baghdad Avenue", "Al-Mutanabbi St", "Aleppo Ring Highway", "Al-Qasr St"],
        "landmarks": ["Citadel of Aleppo", "Great Mosque of Aleppo", "Bab Antakya"],
        "landmark_meshes": ["landmark_fortress", "landmark_mosque"],
        "civil_meshes": ["urban_midrise", "village_villa", "industrial_depot"],
    },
    "taiwan": {
        "lat": 25.17, "lon": 121.44, "query_osm": True,
        "places": ["Danshui", "Bali", "Beitou", "Shilin", "Linkou", "Guandu", "Jinshan", "Keelung"],
        "roads": ["Provincial Highway 2", "Danshui Coastal Blvd", "Guandu Bridge Approach", "West Coast Expressway"],
        "landmarks": ["Fort San Domingo", "Taipei Port Gantry", "Guandu Temple"],
        "landmark_meshes": ["landmark_port_crane", "landmark_tower", "landmark_fortress"],
        "civil_meshes": ["urban_midrise", "suburb_house", "industrial_depot"],
    },
    "dmz": {
        "lat": 37.95, "lon": 126.78, "query_osm": True,
        "places": ["Paju", "Panmunjom", "Munsan", "Yeoncheon", "Cheorwon", "Kaesong", "Chorwon", "Dongducheon"],
        "roads": ["Tongil-ro Highway", "Freedom Bridge Causeway", "Imjin Patrol Road", "Route 37 Corridor"],
        "landmarks": ["Imjingak Observatory", "Cheorwon Fortress", "Dora Tower"],
        "landmark_meshes": ["landmark_tower", "landmark_fortress"],
        "civil_meshes": ["suburb_house", "urban_midrise", "industrial_depot"],
    },
    "suez": {
        "lat": 30.60, "lon": 32.27, "query_osm": True,
        "places": ["Ismailia", "El-Qantara", "Port Said", "Fayed", "Abu Sultan", "El-Timsah", "Suez", "Port Fuad"],
        "roads": ["Ismailia Canal Rd", "Ahmed Hamdi Tunnel Highway", "El-Salam Bridge Causeway", "Sinai Coastal Way"],
        "landmarks": ["Suez Canal Authority Tower", "Port Said Container Quay", "Al-Salehin Mosque"],
        "landmark_meshes": ["landmark_port_crane", "landmark_mosque", "landmark_tower"],
        "civil_meshes": ["village_villa", "urban_midrise", "industrial_depot"],
    },
    "crimea": {
        "lat": 45.35, "lon": 36.47, "query_osm": True,
        "places": ["Kerch", "Taman", "Armiansk", "Krasnoperekopsk", "Dzhankoy", "Feodosia", "Chongar", "Yenikale"],
        "roads": ["Tavrida Highway", "Kerch Strait Causeway", "Chongar Bridge Rd", "Perekop Isthmus Rd"],
        "landmarks": ["Yeni-Kale Fortress", "Kerch Commercial Port", "St. John Cathedral"],
        "landmark_meshes": ["landmark_fortress", "landmark_port_crane"],
        "civil_meshes": ["suburb_house", "urban_midrise", "industrial_depot"],
    },
    "suwalki": {
        "lat": 54.11, "lon": 22.93, "query_osm": True,
        "places": ["Suwalki", "Augustów", "Marijampolė", "Lazdijai", "Sejny", "Kalvarija", "Szypliszki", "Punsk"],
        "roads": ["Via Baltica E67", "DK8 Corridor", "Sejny Forest Highway", "Lake Hańcza Bypass"],
        "landmarks": ["St. Alexander Cathedral", "Augustów Canal Lock", "Suwalki Watchtower"],
        "landmark_meshes": ["landmark_cathedral", "landmark_fortress"],
        "civil_meshes": ["suburb_house", "urban_midrise", "industrial_depot"],
    },
    "panama": {
        "lat": 9.00, "lon": -79.59, "query_osm": True,
        "places": ["Miraflores", "Pedro Miguel", "Balboa", "Ancón", "Paraíso", "Cocolí", "Gamboa", "Diablo"],
        "roads": ["Centennial Bridge Highway", "Gaillard Cut Service Rd", "Amador Causeway", "Avenida Omar Torrijos"],
        "landmarks": ["Miraflores Lock Control Tower", "Balboa Container Terminal", "Bridge of the Americas Pier"],
        "landmark_meshes": ["landmark_port_crane", "landmark_tower"],
        "civil_meshes": ["industrial_depot", "suburb_house", "urban_midrise"],
    },
    "gibraltar": {
        "lat": 36.14, "lon": -5.35, "query_osm": True,
        "places": ["Europort", "Catalan Bay", "La Línea", "Casemates", "Rosia Bay", "Algeciras", "Ocean Village", "Upper Town"],
        "roads": ["Winston Churchill Ave", "Europa Road", "Queensway Quay", "Dudley Ward Way"],
        "landmarks": ["Moorish Castle Bastion", "Gibraltar Container Mole", "Cathedral of St. Mary"],
        "landmark_meshes": ["landmark_fortress", "landmark_port_crane", "landmark_cathedral"],
        "civil_meshes": ["urban_midrise", "village_villa", "industrial_depot"],
    },
    "salang": {
        "lat": 35.31, "lon": 69.04, "query_osm": True,
        "places": ["Salang", "Jabal Saraj", "Charikar", "Khinjan", "Doshi", "Panjshir", "Bagram", "Gulbahar"],
        "roads": ["Salang Highway AH76", "North Portal Switchback", "Panjshir Valley Spur", "Khinjan Gorge Rd"],
        "landmarks": ["Salang Pass Citadel", "Jabal Saraj Fort", "Charikar Grand Mosque"],
        "landmark_meshes": ["landmark_fortress", "landmark_mosque"],
        "civil_meshes": ["village_villa", "industrial_depot", "suburb_house"],
    },
    "golan": {
        "lat": 33.00, "lon": 35.75, "query_osm": True,
        "places": ["Katzrin", "Majdal Shams", "Quneitra", "Tiberias", "Ein Gev", "Mas'ade", "Merom Golan", "Banyas"],
        "roads": ["Route 98 Hermon Rd", "Route 91 Basalt Ridge", "Jordan Crossing Rd", "Galilee Shore Hwy"],
        "landmarks": ["Nimrod Fortress", "Mount Bental Observatory", "Quneitra Mosque"],
        "landmark_meshes": ["landmark_fortress", "landmark_tower", "landmark_mosque"],
        "civil_meshes": ["village_villa", "suburb_house", "industrial_depot"],
    },
    "kashmir": {
        "lat": 33.78, "lon": 78.65, "query_osm": True,
        "places": ["Pangong Tso", "Chushul", "Spangmik", "Srinagar", "Leh", "Kargil", "Tangtse", "Demchok"],
        "roads": ["Chushul-Leh Ridge Highway", "Pangong North Finger Rd", "NH1 Zojila Pass", "Kargil Supply Route"],
        "landmarks": ["Rezang La Bastion", "Leh Palace Fortress", "Shankaracharya Ridge Tower"],
        "landmark_meshes": ["landmark_fortress", "landmark_tower"],
        "civil_meshes": ["village_villa", "suburb_house", "industrial_depot"],
    },
    "bosphorus": {
        "lat": 41.05, "lon": 29.04, "query_osm": True,
        "places": ["Üsküdar", "Beşiktaş", "Kadıköy", "Beykoz", "Sarıyer", "Karaköy", "Ortaköy", "Anadolu Hisarı"],
        "roads": ["O-1 Bosphorus Bridge", "Fatih Sultan Mehmet Hwy", "Kennedy Coastal Ave", "Bağdat Caddesi"],
        "landmarks": ["Rumeli Fortress", "Hagia Sophia / Blue Mosque", "Haydarpaşa Port"],
        "landmark_meshes": ["landmark_mosque", "landmark_fortress", "landmark_port_crane"],
        "civil_meshes": ["urban_midrise", "village_villa", "industrial_depot"],
    },
    "donbas": {
        "lat": 48.02, "lon": 37.80, "query_osm": True,
        "places": ["Donetsk", "Bakhmut", "Pokrovsk", "Kramatorsk", "Avdiivka", "Horlivka", "Sloviansk", "Chasiv Yar"],
        "roads": ["M04 Donetsk-Pokrovsk Hwy", "H20 Steppe Artery", "Bakhmut Industrial Bypass", "T0504 Ridge Rd"],
        "landmarks": ["Donbas Steel Works", "Sviatohirsk Lavra Cathedral", "Slag Heap Citadel"],
        "landmark_meshes": ["landmark_cathedral", "landmark_tower", "industrial_depot"],
        "civil_meshes": ["urban_midrise", "suburb_house", "industrial_depot"],
    },
    "kuwait": {
        "lat": 28.97, "lon": 47.95, "query_osm": True,
        "places": ["Al-Ahmadi", "Burgan", "Mina Abdullah", "Fahaheel", "Wafra", "Al-Jahra", "Mangaf", "Sabahiya"],
        "roads": ["King Fahd Bin Abdul Aziz Rd", "Route 40 Burgan Highway", "Gulf Oil Pipeline Rd", "Fahaheel Expressway"],
        "landmarks": ["Kuwait Towers", "Mina Al-Ahmadi Terminal", "Al-Ahmadi Grand Mosque"],
        "landmark_meshes": ["landmark_tower", "landmark_mosque", "landmark_port_crane"],
        "civil_meshes": ["industrial_depot", "urban_midrise", "village_villa"],
    },
    "rhine": {
        "lat": 50.36, "lon": 7.60, "query_osm": True,
        "places": ["Koblenz", "Lahnstein", "Bendorf", "Neuwied", "Remagen", "Andernach", "Ehrenbreitstein", "Vallendar"],
        "roads": ["A48 Rhine Bridge Hwy", "B9 Left Bank Highway", "B42 Right Bank Rd", "Moselle Crossing Ave"],
        "landmarks": ["Ehrenbreitstein Fortress", "St. Castor Basilica", "Koblenz Rhine Port"],
        "landmark_meshes": ["landmark_fortress", "landmark_cathedral", "landmark_port_crane"],
        "civil_meshes": ["suburb_house", "urban_midrise", "industrial_depot"],
    },
    "okinawa": {
        "lat": 26.33, "lon": 127.80, "query_osm": True,
        "places": ["Naha", "Okinawa City", "Urasoe", "Ginowan", "Chatan", "Itoman", "Nago", "Kadina"],
        "roads": ["Route 58 Coastal Highway", "Okinawa Expressway", "Naha Port Causeway", "Shuri Ridge Blvd"],
        "landmarks": ["Shuri Castle Bastion", "Naha Port Terminal", "Naha Skyline Tower"],
        "landmark_meshes": ["landmark_fortress", "landmark_port_crane", "landmark_tower"],
        "civil_meshes": ["urban_midrise", "suburb_house", "industrial_depot"],
    },
    "alcatraz": {
        "lat": 37.8267, "lon": -122.4230, "query_osm": True,
        "places": ["Fisherman's Wharf", "North Beach", "Marina District", "Sausalito", "Presidio", "Angel Island", "Embarcadero", "Tiburon"],
        "roads": ["Embarcadero Waterfront Hwy", "Golden Gate Approach", "Bay Causeway Bridge", "Lombard Street Grid"],
        "landmarks": ["Alcatraz Cellhouse Fortress", "Coit Observation Tower", "Oakland Container Pier"],
        "landmark_meshes": ["landmark_fortress", "landmark_tower", "landmark_port_crane"],
        "civil_meshes": ["urban_midrise", "suburb_house", "industrial_depot"],
    },
    "downtown": {
        "lat": 40.75, "lon": -73.99, "query_osm": True,
        "places": ["Midtown Core", "Financial District", "Chelsea", "SoHo", "Tribeca", "Murray Hill", "Gramercy", "Battery Park"],
        "roads": ["Fifth Avenue", "Broadway Arterial", "West Side Highway", "42nd Street Crosstown"],
        "landmarks": ["Central Spire Tower", "St. Patrick Cathedral", "Metro Power Exchange"],
        "landmark_meshes": ["landmark_tower", "landmark_cathedral"],
        "civil_meshes": ["urban_midrise", "industrial_depot", "suburb_house"],
    },
    "spratly": {
        "lat": 9.55, "lon": 112.89, "query_osm": False,
        "places": ["Fiery Cross Reef", "Subi Reef", "Mischief Reef", "Itu Aba", "Thitu Island", "Spratly Harbor", "West York", "Swallow Reef"],
        "roads": ["Coral Causeway East", "Main Airstrip Apron", "Reef Ring Road", "North Pier Approach"],
        "landmarks": ["Reef Radar Tower", "Deepwater Fleet Crane", "Sea Wall Bastion"],
        "landmark_meshes": ["landmark_port_crane", "landmark_tower", "landmark_fortress"],
        "civil_meshes": ["industrial_depot", "urban_midrise", "suburb_house"],
    },
    "arctic": {
        "lat": 68.97, "lon": 33.08, "query_osm": False,
        "places": ["Murmansk", "Severomorsk", "Polyarny", "Kola", "Svolvær", "Narvik", "Kirkenes", "Pechenga"],
        "roads": ["R21 Kola Highway", "Fjord Causeway", "Northern Fleet Pier Rd", "Tundra Supply Track"],
        "landmarks": ["Northern Fleet Crane", "Murmansk Comms Tower", "Arctic Naval Bastion"],
        "landmark_meshes": ["landmark_port_crane", "landmark_tower", "landmark_fortress"],
        "civil_meshes": ["urban_midrise", "industrial_depot", "suburb_house"],
    },
    "arabia": {
        "lat": 24.47, "lon": 54.37, "query_osm": False,
        "places": ["Al-Riyadh", "Al-Khobar", "Dammam", "Jubail", "Al-Ain", "Deira", "Jebel Ali", "Musaffah"],
        "roads": ["Sheikh Zayed Hwy", "Desert Oil Corridor", "Corniche Causeway", "King Khalid Rd"],
        "landmarks": ["Emirates Spire Tower", "Grand Gulf Mosque", "Jebel Ali Quay"],
        "landmark_meshes": ["landmark_tower", "landmark_mosque", "landmark_port_crane"],
        "civil_meshes": ["urban_midrise", "village_villa", "industrial_depot"],
    },
    "redsea": {
        "lat": 13.00, "lon": 43.35, "query_osm": False,
        "places": ["Al-Hudaydah", "Mocha", "Aden", "Perim Island", "Assab", "Massawa", "Jazan", "Farasan"],
        "roads": ["Tihama Coastal Highway", "Bab-el-Mandeb Causeway", "Red Sea Port Blvd", "Wadi Pass Rd"],
        "landmarks": ["Mocha Citadel", "Red Sea Port Crane", "Al-Saleh Mosque"],
        "landmark_meshes": ["landmark_fortress", "landmark_port_crane", "landmark_mosque"],
        "civil_meshes": ["village_villa", "urban_midrise", "industrial_depot"],
    },
    "mesopotamia": {
        "lat": 31.30, "lon": 47.45, "query_osm": False,
        "places": ["Basra", "Al-Amarah", "Nasiriyah", "Qurna", "Al-Faw", "Hawizeh", "Karbala", "Tikrit"],
        "roads": ["Tigris Highway 7", "Euphrates Bridge Rd", "Al-Faw Port Corridor", "Marshes Causeway"],
        "landmarks": ["Basra Grand Mosque", "Umm Qasr Port Crane", "Al-Ukhaidir Fortress"],
        "landmark_meshes": ["landmark_mosque", "landmark_port_crane", "landmark_fortress"],
        "civil_meshes": ["village_villa", "urban_midrise", "industrial_depot"],
    },
    "persia": {
        "lat": 31.80, "lon": 51.20, "query_osm": False,
        "places": ["Bushehr", "Shiraz", "Isfahan", "Ahvaz", "Khorramabad", "Dezful", "Abadan", "Yazd"],
        "roads": ["Zagros Ridge Highway", "Persian Gulf Coastal Hwy", "Karun Crossing", "Bushehr Pier Rd"],
        "landmarks": ["Isfahan Shah Mosque", "Arg-e Bam Citadel", "Bushehr Port Crane"],
        "landmark_meshes": ["landmark_mosque", "landmark_fortress", "landmark_port_crane"],
        "civil_meshes": ["village_villa", "urban_midrise", "industrial_depot"],
    },
    "indus": {
        "lat": 31.55, "lon": 74.35, "query_osm": False,
        "places": ["Lahore", "Multan", "Rawalpindi", "Peshawar", "Amritsar", "Sukkur", "Attock", "Jamrud"],
        "roads": ["Grand Trunk Road N-5", "Khyber Pass Highway", "Indus Canal Rd", "M-2 Motorway"],
        "landmarks": ["Jamrud Fort", "Badshahi Mosque", "Minar Observation Tower"],
        "landmark_meshes": ["landmark_fortress", "landmark_mosque", "landmark_tower"],
        "civil_meshes": ["village_villa", "urban_midrise", "industrial_depot"],
    },
    "eastasia": {
        "lat": 30.85, "lon": 111.00, "query_osm": False,
        "places": ["Yichang", "Chongqing", "Yokosuka", "Nagasaki", "Kure", "Wuhan", "Fuzhou", "Saipan"],
        "roads": ["Yangtze Riverway", "G42 Gorge Expressway", "Coastal Rail Causeway", "Bay Ring Highway"],
        "landmarks": ["Three Gorges Tower", "Yokosuka Harbor Crane", "Himeji Citadel"],
        "landmark_meshes": ["landmark_tower", "landmark_port_crane", "landmark_fortress"],
        "civil_meshes": ["urban_midrise", "suburb_house", "industrial_depot"],
    },
    "med": {
        "lat": 36.85, "lon": 27.15, "query_osm": False,
        "places": ["Rhodes", "Kos", "Patmos", "Samos", "Trabzon", "Samsun", "Izmir", "Chania"],
        "roads": ["Aegean Coastal Rd", "D010 Black Sea Hwy", "Harbor Mole Causeway", "Anatolian Pass Rd"],
        "landmarks": ["Palace of Grand Master", "Aegean Port Terminal", "Byzantine Cathedral"],
        "landmark_meshes": ["landmark_fortress", "landmark_port_crane", "landmark_cathedral"],
        "civil_meshes": ["village_villa", "urban_midrise", "industrial_depot"],
    },
    "europe": {
        "lat": 46.85, "lon": 17.75, "query_osm": False,
        "places": ["Siófok", "Keszthely", "Balatonfüred", "Tihany", "Tbilisi", "Gori", "Perm", "Chelyabinsk"],
        "roads": ["M7 Balaton Freeway", "Georgian Military Hwy", "Trans-Ural Corridor", "Mill Valley Road"],
        "landmarks": ["Tihany Abbey Cathedral", "Narikala Fortress", "Regional Radio Tower"],
        "landmark_meshes": ["landmark_cathedral", "landmark_fortress", "landmark_tower"],
        "civil_meshes": ["suburb_house", "urban_midrise", "industrial_depot"],
    },
    "africa_sahara": {
        "lat": 29.20, "lon": 25.52, "query_osm": False,
        "places": ["Siwa", "Marsa Matruh", "El-Alamein", "Kufra", "Sabha", "Ghadames", "Tamanrasset", "Ain Salah"],
        "roads": ["Trans-Sahara Highway", "Siwa Oasis Track", "Sinai Ridge Road", "Matruh Coast Hwy"],
        "landmarks": ["Shali Mud Fortress", "Oasis Grand Mosque", "Desert Comms Relay"],
        "landmark_meshes": ["landmark_fortress", "landmark_mosque", "landmark_tower"],
        "civil_meshes": ["village_villa", "industrial_depot", "suburb_house"],
    },
    "caribbean": {
        "lat": 23.13, "lon": -82.36, "query_osm": False,
        "places": ["Havana Vieja", "Vedado", "Miramar", "Varadero", "Matanzas", "Cárdenas", "Mariel", "Cojímar"],
        "roads": ["Malecón Coastal Blvd", "Vía Blanca Highway", "Havana Bay Causeway", "Mariel Port Artery"],
        "landmarks": ["Castillo del Morro", "Mariel Container Quay", "Havana Cathedral"],
        "landmark_meshes": ["landmark_fortress", "landmark_port_crane", "landmark_cathedral"],
        "civil_meshes": ["village_villa", "urban_midrise", "industrial_depot"],
    },
    "levant": {
        "lat": 33.85, "lon": 35.85, "query_osm": False,
        "places": ["Zahle", "Baalbek", "Chtaura", "Sidon", "Tyre", "Nabatieh", "Beiteddine", "Bint Jbeil"],
        "roads": ["Beirut-Damascus Hwy", "Beqaa Valley Spine", "Litani Crossing Rd", "Chouf Ridge Rd"],
        "landmarks": ["Baalbek Citadel", "Al-Mansouri Mosque", "Chouf Communications Tower"],
        "landmark_meshes": ["landmark_fortress", "landmark_mosque", "landmark_tower"],
        "civil_meshes": ["village_villa", "urban_midrise", "industrial_depot"],
    },
    "caspian": {
        "lat": 40.40, "lon": 49.88, "query_osm": False,
        "places": ["Baku", "Sumqayit", "Alyat", "Aktau", "Makhachkala", "Astrakhan", "Turkmenbashi", "Neft Dashlari"],
        "roads": ["Caspian Coastal Highway", "Baku-Alyat Expressway", "Oil Rocks Causeway", "Absheron Ring Rd"],
        "landmarks": ["Flame Spire Tower", "Alyat Port Terminal", "Maiden Fortress"],
        "landmark_meshes": ["landmark_tower", "landmark_port_crane", "landmark_fortress"],
        "civil_meshes": ["industrial_depot", "urban_midrise", "village_villa"],
    },
}

# Explicit mapping for all 98 unique maps -> (lat, lon, archetype, biome, region_key)
MAP_GEO_SPECS: Dict[str, Tuple[float, float, str, str, str]] = {
    # 60 Manifest Maps
    "strait":          (26.58,  56.45, "HormuzStrait",   "coastal_desert",       "hormuz"),
    "oasis":           (29.20,  25.52, "CrimeaIsthmus",  "desert_oasis",         "africa_sahara"),
    "arctic":          (68.97,  33.08, "GibraltarRock",  "arctic_tundra",        "arctic"),
    "islands":         (24.50, 123.80, "TaiwanStrait",   "coastal_subtropical",  "okinawa"),
    "bosphorus":       (41.05,  29.04, "GibraltarRock",  "mediterranean_strait", "bosphorus"),
    "golan":           (33.00,  35.75, "DniproUrban",    "levant_mountain",      "golan"),
    "dnipro":          (48.46,  35.04, "DniproUrban",    "urban_river",          "dnipro"),
    "rubalkhali":      (20.50,  50.50, "SuezCanal",      "desert_dunes",         "arabia"),
    "emirates":        (25.20,  55.27, "HormuzStrait",   "coastal_desert",       "arabia"),
    "indus":           (27.70,  68.85, "DniproUrban",    "temperate_river",      "indus"),
    "kashmir":         (34.09,  74.80, "DniproUrban",    "alpine_valley",        "kashmir"),
    "taiwan":          (25.17, 121.44, "TaiwanStrait",   "coastal_subtropical",  "taiwan"),
    "honshu":          (35.28, 139.67, "TaiwanStrait",   "temperate_coast",      "eastasia"),
    "dmz":             (37.95, 126.78, "DniproUrban",    "fortified_valley",     "dmz"),
    "nile":            (30.05,  31.24, "SuezCanal",      "desert_canal",         "suez"),
    "caribbean":       (23.13, -82.36, "TaiwanStrait",   "tropical_coast",       "caribbean"),
    "khyber":          (34.09,  71.14, "SalangPass",     "alpine_mountain",      "indus"),
    "euphrates":       (34.45,  40.95, "SuezCanal",      "desert_river",         "mesopotamia"),
    "caspian":         (40.40,  49.88, "CrimeaIsthmus",  "steppe_coast",         "caspian"),
    "aleppo":          (36.20,  37.16, "FuldaGap",       "urban_levant",         "aleppo"),
    "gaza":            (31.50,  34.47, "FuldaGap",       "urban_levant",         "gaza"),
    "anatolia":        (39.75,  39.50, "AlpineMountain", "alpine_mountain",      "med"),
    "babelmandeb":     (12.60,  43.38, "HormuzStrait",   "coastal_desert",       "redsea"),
    "taiga":           (58.50,  92.00, "SuwalkiGap",     "boreal_taiga",         "arctic"),
    "hawizeh":         (31.60,  47.65, "SuezCanal",      "desert_marsh",         "mesopotamia"),
    "sahara":          (23.80,  11.50, "FuldaGap",       "desert_dunes",         "africa_sahara"),
    "caucasus":        (42.55,  44.45, "AlpineMountain", "alpine_mountain",      "europe"),
    "crimea":          (46.15,  33.68, "CrimeaIsthmus",  "steppe_coast",         "crimea"),
    "punjab":          (31.55,  74.35, "DniproUrban",    "temperate_river",      "indus"),
    "tihama":          (14.80,  42.95, "HormuzStrait",   "coastal_desert",       "redsea"),
    "najd":            (24.71,  46.68, "SalangPass",     "desert_escarpment",    "arabia"),
    "ural":            (56.84,  60.61, "SuwalkiGap",     "snow_ridge",           "europe"),
    "aegean":          (37.45,  25.35, "GibraltarRock",  "mediterranean_coast",  "med"),
    "yangtze":         (30.82, 111.00, "DniproUrban",    "temperate_gorge",      "eastasia"),
    "kuwait":          (28.97,  47.95, "FuldaGap",       "desert_oilfield",      "kuwait"),
    "rhine":           (50.36,   7.60, "DniproUrban",    "temperate_river",      "rhine"),
    "hindukush":       (35.85,  71.20, "SalangPass",     "alpine_mountain",      "salang"),
    "gulfoil":         (27.50,  49.80, "HormuzStrait",   "coastal_desert",       "kuwait"),
    "coral":           (16.50, 112.20, "TaiwanStrait",   "tropical_atoll",       "spratly"),
    "hormuz":          (26.75,  56.35, "HormuzStrait",   "coastal_desert",       "hormuz"),
    "harbour":         (36.85,  -7.95, "GibraltarRock",  "temperate_harbor",     "gibraltar"),
    "atoll":           ( 7.10, 171.37, "TaiwanStrait",   "tropical_atoll",       "spratly"),
    "donbas":          (48.02,  37.80, "DniproUrban",    "steppe_river",         "donbas"),
    "golanplateau":    (33.12,  35.78, "AlpineMountain", "levant_mountain",      "golan"),
    "dmziron":         (38.22, 127.22, "DniproUrban",    "fortified_valley",     "dmz"),
    "beqaa":           (33.85,  35.90, "DniproUrban",    "levant_mountain",      "levant"),
    "hormuzgate":      (26.58,  56.26, "HormuzStrait",   "coastal_desert",       "hormuz"),
    "tarbasin":        (29.85,  47.40, "FuldaGap",       "desert_oilfield",      "kuwait"),
    "splitridge":      (43.25,  42.65, "AlpineMountain", "snow_ridge",           "europe"),
    "ferryquarter":    (50.36,   7.62, "DniproUrban",    "urban_river",          "rhine"),
    "breakwater":      (36.14,  -5.35, "GibraltarRock",  "mediterranean_strait", "gibraltar"),
    "fourmills":       (50.62,   9.72, "FuldaGap",       "temperate_forest",     "fulda"),
    "sixroads":        (46.85,  17.75, "DniproUrban",    "temperate_lake",       "europe"),
    # 7 New Canonical Maps
    "suwalki_gap":     (54.15,  23.18, "SuwalkiGap",     "baltic_corridor",      "suwalki"),
    "south_china_sea": ( 9.55, 112.89, "TaiwanStrait",   "tropical_atoll",       "spratly"),
    "panama_canal":    ( 9.00, -79.59, "PanamaLocks",    "tropical_canal",       "panama"),
    "gibraltar":       (36.14,  -5.35, "GibraltarRock",  "mediterranean_rock",   "gibraltar"),
    "kashmir_lac":     (33.78,  78.65, "DniproUrban",    "alpine_lake",          "kashmir"),
    "alcatraz_rock":   (37.83, -122.42,"GibraltarRock",  "coastal_bay",          "alcatraz"),
    "downtown_metro":  (40.75, -73.99, "FuldaGap",       "urban_metro",          "downtown"),
    # 38 Additional PagesMaps
    "salang_pass":     (35.31,  69.04, "SalangPass",     "alpine_mountain",      "salang"),
    "koblenz_rhine":   (50.36,   7.60, "DniproUrban",    "temperate_river",      "rhine"),
    "farasan_islands": (16.70,  42.10, "HormuzStrait",   "coastal_desert",       "redsea"),
    "dahlak_islands":  (15.70,  40.10, "HormuzStrait",   "coastal_desert",       "redsea"),
    "yemen_tihama":    (14.80,  43.00, "HormuzStrait",   "coastal_desert",       "redsea"),
    "zagros":          (32.50,  50.10, "SalangPass",     "alpine_mountain",      "persia"),
    "bushehr_port":    (28.92,  50.82, "HormuzStrait",   "coastal_desert",       "persia"),
    "taiwan_strait":   (24.80, 120.40, "TaiwanStrait",   "coastal_subtropical",  "taiwan"),
    "murmansk":        (68.97,  33.08, "GibraltarRock",  "arctic_tundra",        "arctic"),
    "khyber_pass":     (34.09,  71.14, "SalangPass",     "alpine_mountain",      "indus"),
    "hajar_mountains": (23.23,  57.37, "SalangPass",     "desert_escarpment",    "arabia"),
    "southern_marshes":(31.00,  47.10, "SuezCanal",      "desert_marsh",         "mesopotamia"),
    "black_sea_coast": (41.00,  39.72, "CrimeaIsthmus",  "temperate_coast",      "med"),
    "suez_canal":      (30.59,  32.28, "SuezCanal",      "desert_canal",         "suez"),
    "fulda_gap":       (50.62,   9.72, "FuldaGap",       "temperate_forest",     "fulda"),
    "okinawa":         (26.33, 127.80, "TaiwanStrait",   "coastal_subtropical",  "okinawa"),
    "lofoten":         (68.21,  14.56, "GibraltarRock",  "arctic_tundra",        "arctic"),
    "south_lebanon":   (33.27,  35.43, "AlpineMountain", "levant_mountain",      "levant"),
    "bandar_abbas":    (27.18,  56.27, "HormuzStrait",   "coastal_desert",       "hormuz"),
    "yemen_highlands": (15.37,  44.19, "SalangPass",     "desert_escarpment",    "redsea"),
    "hawizeh_marshes": (31.55,  47.65, "SuezCanal",      "desert_marsh",         "mesopotamia"),
    "dodecanese":      (36.44,  28.22, "GibraltarRock",  "mediterranean_coast",  "med"),
    "donbas_steppe":   (48.02,  37.80, "FuldaGap",       "steppe_plains",        "donbas"),
    "mesopotamia":     (31.30,  46.80, "SuezCanal",      "desert_river",         "mesopotamia"),
    "persian_plateau": (32.65,  51.67, "FuldaGap",       "desert_plateau",       "persia"),
    "siberian_taiga":  (60.00,  95.00, "SuwalkiGap",     "boreal_taiga",         "arctic"),
    "lake_balaton":    (46.85,  17.75, "DniproUrban",    "temperate_lake",       "europe"),
    "mariana_islands": (15.18, 145.75, "TaiwanStrait",   "tropical_atoll",       "eastasia"),
    "aegean_islands":  (37.45,  25.35, "GibraltarRock",  "mediterranean_coast",  "med"),
    "korean_dmz":      (38.22, 127.22, "KoreanDMZ",      "fortified_mountain",   "dmz"),
    "empty_quarter":   (20.50,  50.50, "FuldaGap",       "desert_dunes",         "arabia"),
    "siwa_oasis":      (29.20,  25.52, "FuldaGap",       "desert_oasis",         "africa_sahara"),
    "marshall_islands":( 7.10, 171.37, "TaiwanStrait",   "tropical_atoll",       "spratly"),
    "hindu_kush":      (35.85,  71.20, "SalangPass",     "alpine_mountain",      "salang"),
    "kuwait_burgan":   (28.97,  47.95, "FuldaGap",       "desert_oilfield",      "kuwait"),
    "rhine_front":     (50.36,   7.60, "DniproUrban",    "temperate_river",      "rhine"),
    "yangtze_gorges":  (30.82, 111.00, "DniproUrban",    "temperate_gorge",      "eastasia"),
    "sinai_mesa":      (29.90,  33.60, "FuldaGap",       "desert_escarpment",    "suez"),
}

# ------------------------------------------------------------------------------
# Pure-Stdlib + NumPy PNG Codec (Decode Terrarium RGB + Encode Minimap PNG)
# ------------------------------------------------------------------------------
def _paeth(a: np.ndarray, b: np.ndarray, c: np.ndarray) -> np.ndarray:
    p = a.astype(np.int32) + b.astype(np.int32) - c.astype(np.int32)
    pa = np.abs(p - a)
    pb = np.abs(p - b)
    pc = np.abs(p - c)
    return np.where((pa <= pb) & (pa <= pc), a, np.where(pb <= pc, b, c)).astype(np.uint8)


def decode_png_rgb(raw: bytes) -> Optional[np.ndarray]:
    """Decode an 8-bit RGB/RGBA PNG into (H, W, 3) uint8 numpy array."""
    if len(raw) < 24 or raw[:8] != b"\x89PNG\r\n\x1a\n":
        return None
    pos = 8
    w = h = bit_depth = color_type = 0
    idat_parts = []
    while pos + 8 <= len(raw):
        clen, ctype = struct.unpack(">I4s", raw[pos : pos + 8])
        pos += 8
        cdata = raw[pos : pos + clen]
        pos += clen + 4
        if ctype == b"IHDR":
            w, h, bit_depth, color_type, _, _, _ = struct.unpack(">IIBBBBB", cdata)
        elif ctype == b"IDAT":
            idat_parts.append(cdata)
        elif ctype == b"IEND":
            break
    if w <= 0 or h <= 0 or bit_depth != 8 or color_type not in (2, 6):
        return None
    bpp = 3 if color_type == 2 else 4
    stride = w * bpp
    decomp = zlib.decompress(b"".join(idat_parts))
    if len(decomp) < h * (1 + stride):
        return None
    arr = np.frombuffer(decomp[: h * (1 + stride)], dtype=np.uint8).reshape((h, 1 + stride))
    filters = arr[:, 0]
    scan = arr[:, 1:].copy()
    out = np.zeros_like(scan)
    for y in range(h):
        ft = int(filters[y])
        row = scan[y].astype(np.int32)
        prev = out[y - 1].astype(np.int32) if y > 0 else np.zeros(stride, dtype=np.int32)
        if ft == 0:
            out[y] = row.astype(np.uint8)
        elif ft == 1:
            for i in range(bpp, stride):
                row[i] = (row[i] + row[i - bpp]) & 0xFF
            out[y] = row.astype(np.uint8)
        elif ft == 2:
            out[y] = ((row + prev) & 0xFF).astype(np.uint8)
        elif ft == 3:
            for i in range(stride):
                left = int(row[i - bpp]) if i >= bpp else 0
                row[i] = (row[i] + ((left + int(prev[i])) >> 1)) & 0xFF
            out[y] = row.astype(np.uint8)
        elif ft == 4:
            for i in range(stride):
                a = int(row[i - bpp]) if i >= bpp else 0
                b = int(prev[i])
                c = int(prev[i - bpp]) if i >= bpp else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                row[i] = (row[i] + pr) & 0xFF
            out[y] = row.astype(np.uint8)
    rgb = out.reshape((h, w, bpp))[:, :, :3]
    return rgb


def encode_png_rgb(path: Path, rgb: np.ndarray) -> None:
    h, w, _ = rgb.shape
    raw_rows = np.zeros((h, 1 + w * 3), dtype=np.uint8)
    raw_rows[:, 1:] = rgb.reshape((h, w * 3))
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    idat = zlib.compress(raw_rows.tobytes(), level=6)

    def chunk(tag: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)

    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(
        b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", idat) + chunk(b"IEND", b"")
    )


# ------------------------------------------------------------------------------
# AWS Terrarium DEM Tile Fetcher & Mosaic Sampler
# ------------------------------------------------------------------------------
def latlon_to_tile_xy(lat: float, lon: float, z: int) -> Tuple[float, float]:
    n = float(1 << z)
    tx = (lon + 180.0) / 360.0 * n
    lat_r = math.radians(max(-85.0, min(85.0, lat)))
    ty = (1.0 - math.asinh(math.tan(lat_r)) / math.pi) / 2.0 * n
    return tx, ty


def fetch_terrarium_tile(z: int, x: int, y: int) -> Optional[np.ndarray]:
    n = 1 << z
    x = x % n
    y = max(0, min(n - 1, y))
    cache_file = CACHE_DIR / f"terrarium_{z}_{x}_{y}.png"
    raw = None
    if cache_file.is_file() and cache_file.stat().st_size > 100:
        raw = cache_file.read_bytes()
    else:
        url = f"https://s3.amazonaws.com/elevation-tiles-prod/terrarium/{z}/{x}/{y}.png"
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "WW3RealWorldDEM/1.0"})
            with urllib.request.urlopen(req, timeout=8) as resp:
                if resp.status == 200:
                    raw = resp.read()
                    CACHE_DIR.mkdir(parents=True, exist_ok=True)
                    cache_file.write_bytes(raw)
        except Exception:
            raw = None
    if raw is None:
        return None
    rgb = decode_png_rgb(raw)
    if rgb is None:
        return None
    r = rgb[:, :, 0].astype(np.float32)
    g = rgb[:, :, 1].astype(np.float32)
    b = rgb[:, :, 2].astype(np.float32)
    elev_m = (r * 256.0 + g + b / 256.0) - 32768.0
    return elev_m


def _deterministic_relief(nx: int, ny: int, seed_str: str) -> np.ndarray:
    h = int(hashlib.md5(seed_str.encode("utf-8")).hexdigest()[:8], 16)
    xs = np.linspace(-3.2, 3.2, nx, dtype=np.float32)[None, :]
    ys = np.linspace(-2.5, 2.5, ny, dtype=np.float32)[:, None]
    p1 = (h & 255) * 0.025
    p2 = ((h >> 8) & 255) * 0.025
    z = (
        0.45 * np.sin(xs * 1.4 + p1) * np.cos(ys * 1.3 + p2)
        + 0.30 * np.sin(xs * 2.9 - ys * 2.1 + p2)
        + 0.15 * np.cos(xs * 5.4 + ys * 4.7 + p1)
    )
    return ((z - z.min()) / max(1e-5, float(z.max() - z.min()))).astype(np.float32)


def sample_dem_grid(arch_name: str, nx: int = GRID_NX, ny: int = GRID_NY) -> Tuple[np.ndarray, str]:
    """Sample real AWS Terrarium DEM over archetype bbox -> normalized [0..1] array (ny, nx)."""
    spec = TERRAIN_ARCHETYPES[arch_name]
    lat, lon, z, bbox_km = spec["lat"], spec["lon"], spec["z"], spec["bbox_km"]
    tx_c, ty_c = latlon_to_tile_xy(lat, lon, z)

    # Approximate tile span in km at this latitude
    km_per_tile = 40075.0 * math.cos(math.radians(lat)) / float(1 << z)
    half_tiles_x = max(0.25, min(1.2, (bbox_km * 0.5) / max(4.0, km_per_tile)))
    half_tiles_y = half_tiles_x * (SPAN_Y_CM / SPAN_X_CM)

    x_min_t, x_max_t = tx_c - half_tiles_x, tx_c + half_tiles_x
    y_min_t, y_max_t = ty_c - half_tiles_y, ty_c + half_tiles_y
    ix0, ix1 = int(math.floor(x_min_t)), int(math.floor(x_max_t))
    iy0, iy1 = int(math.floor(y_min_t)), int(math.floor(y_max_t))

    tiles: Dict[Tuple[int, int], np.ndarray] = {}
    ok_tiles = 0
    for ty in range(iy0, iy1 + 1):
        for tx in range(ix0, ix1 + 1):
            arr = fetch_terrarium_tile(z, tx, ty)
            if arr is not None:
                tiles[(tx, ty)] = arr
                ok_tiles += 1

    if ok_tiles == 0:
        return _deterministic_relief(nx, ny, arch_name), "fallback_relief"

    # Assemble mosaic
    mw = (ix1 - ix0 + 1) * 256
    mh = (iy1 - iy0 + 1) * 256
    mosaic = np.zeros((mh, mw), dtype=np.float32)
    valid_vals = []
    for (tx, ty), arr in tiles.items():
        ox = (tx - ix0) * 256
        oy = (ty - iy0) * 256
        mosaic[oy : oy + 256, ox : ox + 256] = arr
        valid_vals.append(arr)
    mean_v = float(np.mean(np.concatenate([v.ravel() for v in valid_vals])))
    for ty in range(iy0, iy1 + 1):
        for tx in range(ix0, ix1 + 1):
            if (tx, ty) not in tiles:
                ox = (tx - ix0) * 256
                oy = (ty - iy0) * 256
                mosaic[oy : oy + 256, ox : ox + 256] = mean_v

    # Bilinear sample across (x_min_t..x_max_t, y_min_t..y_max_t)
    ux = np.linspace((x_min_t - ix0) * 256.0, (x_max_t - ix0) * 256.0, nx, dtype=np.float32)
    uy = np.linspace((y_min_t - iy0) * 256.0, (y_max_t - iy0) * 256.0, ny, dtype=np.float32)
    ux = np.clip(ux, 0.0, mw - 1.001)
    uy = np.clip(uy, 0.0, mh - 1.001)

    x0 = np.floor(ux).astype(np.int32)[None, :]
    x1 = np.minimum(mw - 1, x0 + 1)
    fx = (ux - x0[0])[None, :]

    y0 = np.floor(uy).astype(np.int32)[:, None]
    y1 = np.minimum(mh - 1, y0 + 1)
    fy = (uy - y0[:, 0])[:, None]

    v00 = mosaic[y0, x0]
    v10 = mosaic[y0, x1]
    v01 = mosaic[y1, x0]
    v11 = mosaic[y1, x1]
    sampled = (v00 * (1.0 - fx) + v10 * fx) * (1.0 - fy) + (v01 * (1.0 - fx) + v11 * fx) * fy

    # Blend subtle local tactical relief if DEM is ultra-flat (e.g., sea-level plains)
    span_m = float(np.percentile(sampled, 98) - np.percentile(sampled, 2))
    lo = float(np.percentile(sampled, 2))
    hi = max(lo + 8.0, float(np.percentile(sampled, 98)))
    norm = np.clip((sampled - lo) / (hi - lo), 0.0, 1.0)
    if span_m < 18.0:
        rel = _deterministic_relief(nx, ny, arch_name)
        blend = 0.55 if span_m < 5.0 else 0.30
        norm = norm * (1.0 - blend) + rel * blend

    return norm.astype(np.float32), f"terrarium_z{z}_{ok_tiles}tiles"


# ------------------------------------------------------------------------------
# Sculpted Playable Terrain Field (DEM + Flat Bases + Road Grades + Water Channel)
# ------------------------------------------------------------------------------
def _smoothstep_np(t: np.ndarray) -> np.ndarray:
    t = np.clip(t, 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def _dist_seg_np(px: np.ndarray, py: np.ndarray, ax: float, ay: float, bx: float, by: float) -> np.ndarray:
    vx, vy = bx - ax, by - ay
    l2 = vx * vx + vy * vy
    if l2 < 1e-6:
        return np.hypot(px - ax, py - ay)
    t = np.clip(((px - ax) * vx + (py - ay) * vy) / l2, 0.0, 1.0)
    return np.hypot(px - (ax + t * vx), py - (ay + t * vy))


def sculpt_archetype_terrain(arch_name: str) -> Dict[str, Any]:
    """
    Produces playable 221x177 arrays:
      z_cm, r_dirt, g_asphalt, b_wet, a_rubble, dem_source
    """
    spec = TERRAIN_ARCHETYPES[arch_name]
    dem_norm, dem_src = sample_dem_grid(arch_name, GRID_NX, GRID_NY)

    xs_1d = np.linspace(-SPAN_X_CM * 0.5, SPAN_X_CM * 0.5, GRID_NX, dtype=np.float32)
    ys_1d = np.linspace(-SPAN_Y_CM * 0.5, SPAN_Y_CM * 0.5, GRID_NY, dtype=np.float32)
    px, py = np.meshgrid(xs_1d, ys_1d)

    min_cm = float(spec["min_cm"])
    max_cm = float(spec["max_cm"])
    base_z = float(spec["base_z"])
    has_water = bool(spec["has_water"])
    ch_hw = float(spec["channel_hw"])
    ch_depth = float(spec["channel_depth"])
    ch_mode = spec["channel_mode"]

    # Map real-world DEM height to playable vertical envelope
    z = min_cm + (dem_norm ** 1.15) * (max_cm - min_cm)

    # Archetype-specific tactical macro framing
    if arch_name in ("SalangPass", "AlpineMountain", "KoreanDMZ"):
        # Raise N/S flanking ridges while keeping a playable central corridor
        pass_y = 1100.0 * np.sin(px / 5400.0) if arch_name == "SalangPass" else 0.0
        flank = _smoothstep_np((np.abs(py - pass_y) - 3600.0) / 8500.0)
        z = np.clip(z * (0.45 + 0.55 * flank) + flank * (max_cm * 0.34), min_cm, max_cm)
    elif arch_name == "GibraltarRock":
        # Iconic steep limestone massif in the north-east/north-west overlooking strait
        rock_d = np.hypot((px - 5400.0) / 5200.0, (py - 8200.0) / 5400.0)
        rock_w = _smoothstep_np(1.0 - rock_d)
        z = np.clip(z * 0.72 + rock_w * 320.0, min_cm, max_cm)

    # Smooth flat playable base plateaus at (-11000, 0) and (+11000, 0)
    d_b0 = np.hypot(px + 11000.0, py)
    d_b1 = np.hypot(px - 11000.0, py)
    base_flat = np.maximum(
        _smoothstep_np(1.0 - (d_b0 - 2600.0) / 1800.0),
        _smoothstep_np(1.0 - (d_b1 - 2600.0) / 1800.0),
    )
    z = z * (1.0 - base_flat) + base_z * base_flat

    # Carve & grade clean tactical road corridors (Main E-W + N/S bypass loops)
    road_pts = [
        [(-26000.0, 0.0), (-11000.0, 0.0), (0.0, 0.0), (11000.0, 0.0), (26000.0, 0.0)],
        [(-11000.0, 0.0), (-6200.0, 5600.0), (0.0, 6200.0), (6200.0, 5600.0), (11000.0, 0.0)],
        [(-11000.0, 0.0), (-6200.0, -5600.0), (0.0, -6200.0), (6200.0, -5600.0), (11000.0, 0.0)],
    ]
    road_d = np.full_like(px, 1e9)
    for idx, pts in enumerate(road_pts):
        rw = 480.0 if idx == 0 else 310.0
        for i in range(len(pts) - 1):
            d = _dist_seg_np(px, py, pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1]) - rw * 0.5
            road_d = np.minimum(road_d, d)

    road_w = _smoothstep_np(1.0 - np.maximum(0.0, road_d) / 420.0)
    road_target = np.clip(base_z + (z - base_z) * 0.25, base_z - 6.0, base_z + 95.0)
    z = z * (1.0 - road_w * 0.86) + road_target * (road_w * 0.86)

    # Water channel ONLY for has_water archetypes!
    b_wet = np.zeros_like(z)
    if has_water:
        if ch_mode == "river":
            meander_x = 420.0 * np.sin(py / 4600.0)
        elif ch_mode == "canal":
            meander_x = 0.0
        else:
            meander_x = 320.0 * np.sin(py / 6200.0)

        dist_x = np.abs(px - meander_x)
        # Keep channel safely inside |X| < 2450 building exclusion zone
        channel_mask = _smoothstep_np(1.0 - (dist_x - ch_hw * 0.58) / (ch_hw * 0.52))
        shore_mask = _smoothstep_np(1.0 - (dist_x - ch_hw * 0.50) / (ch_hw * 0.90))
        z = z * (1.0 - channel_mask) + ch_depth * channel_mask
        # Smooth shoreline transition near channel edges
        shore_target = np.clip(z, -20.0, base_z + 45.0)
        z = z * (1.0 - (shore_mask - channel_mask) * 0.5) + shore_target * ((shore_mask - channel_mask) * 0.5)
        b_wet = np.clip(shore_mask * 0.92 + np.where(z < 12.0, 0.85, 0.0), 0.0, 1.0)
    else:
        z = np.maximum(20.0, z)

    # Vertex color splat channels (R=dirt, G=asphalt, B=wet, A=rubble/rock)
    r_dirt = np.clip((0.35 + 0.65 * (1.0 - dem_norm)) * (1.0 - road_w * 0.82) * (1.0 - b_wet * 0.7), 0.0, 1.0)
    g_asphalt = np.clip(road_w * 0.92 + base_flat * 0.20, 0.0, 1.0)
    a_rubble = np.clip(np.maximum(0.0, (z - (base_z + 110.0)) / max(120.0, max_cm - base_z)) * 0.85, 0.0, 1.0)

    return {
        "z_cm": z.astype(np.float32),
        "r_dirt": r_dirt.astype(np.float32),
        "g_asphalt": g_asphalt.astype(np.float32),
        "b_wet": b_wet.astype(np.float32),
        "a_rubble": a_rubble.astype(np.float32),
        "dem_source": dem_src,
        "has_water": has_water,
    }


# ------------------------------------------------------------------------------
# Terrain GLB Exporter (Blender bpy/bmesh primary + Pure-Stdlib Fallback)
# ------------------------------------------------------------------------------
def export_terrain_glb_blender(arch_name: str, field: Dict[str, Any], out_path: Path) -> dict:
    import bpy
    import bmesh

    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.length_unit = "CENTIMETERS"
    scene.unit_settings.scale_length = 1.0

    z_arr = field["z_cm"]
    r_arr = field["r_dirt"]
    g_arr = field["g_asphalt"]
    b_arr = field["b_wet"]
    a_arr = field["a_rubble"]

    nx, ny = GRID_NX, GRID_NY
    dx = SPAN_X_CM / (nx - 1)
    dy = SPAN_Y_CM / (ny - 1)

    bm = bmesh.new()
    verts = [[None] * nx for _ in range(ny)]
    for iy in range(ny):
        y_cm = -SPAN_Y_CM * 0.5 + iy * dy
        for ix in range(nx):
            x_cm = -SPAN_X_CM * 0.5 + ix * dx
            z_cm = float(z_arr[iy, ix])
            # Convert directly to meters (1 Blender unit = 1 m = 100 UE cm)
            verts[iy][ix] = bm.verts.new((x_cm * 0.01, y_cm * 0.01, z_cm * 0.01))

    bm.verts.ensure_lookup_table()
    for iy in range(ny - 1):
        for ix in range(nx - 1):
            v00 = verts[iy][ix]
            v10 = verts[iy][ix + 1]
            v01 = verts[iy + 1][ix]
            v11 = verts[iy + 1][ix + 1]
            f1 = bm.faces.new((v00, v10, v11))
            f1.smooth = True
            f2 = bm.faces.new((v00, v11, v01))
            f2.smooth = True

    bm.normal_update()

    # Metric UV0 (240 cm world tile scale)
    uv_layer = bm.loops.layers.uv.new("UVMap")
    inv_uv = 1.0 / (METRIC_UV_SCALE_CM * 0.01)  # per meter
    for f in bm.faces:
        for loop in f.loops:
            co = loop.vert.co
            loop[uv_layer].uv = (co.x * inv_uv, co.y * inv_uv)

    mesh_name = f"SM_WW3_Terrain_{arch_name}"
    mesh = bpy.data.meshes.new(mesh_name)
    bm.to_mesh(mesh)
    bm.free()

    # Vertex colors (COLOR_0) on POINT domain
    col_attr = mesh.color_attributes.new(name="Col", type="BYTE_COLOR", domain="POINT")
    idx = 0
    for iy in range(ny):
        for ix in range(nx):
            col_attr.data[idx].color = (
                float(r_arr[iy, ix]),
                float(g_arr[iy, ix]),
                float(b_arr[iy, ix]),
                float(a_arr[iy, ix]),
            )
            idx += 1

    mat = bpy.data.materials.new(name="M_WW3_CoH3_Terrain")
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = next((n for n in nt.nodes if n.type == "BSDF_PRINCIPLED"), None)
    if bsdf:
        vcol = nt.nodes.new("ShaderNodeVertexColor")
        vcol.layer_name = "Col"
        nt.links.new(vcol.outputs["Color"], bsdf.inputs["Base Color"])
        bsdf.inputs["Roughness"].default_value = 0.90
    mesh.materials.append(mat)
    mesh.update()

    obj = bpy.data.objects.new(mesh_name, mesh)
    bpy.context.collection.objects.link(obj)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj

    out_path.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.export_scene.gltf(
        filepath=str(out_path),
        export_format="GLB",
        use_selection=True,
        export_apply=True,
        export_yup=True,
        export_normals=True,
        export_tangents=True,
        export_materials="EXPORT",
        export_attributes=True,
    )

    return {
        "file": str(out_path),
        "dem_source": field["dem_source"],
        "has_water": field["has_water"],
        "min_z_cm": round(float(z_arr.min()), 2),
        "max_z_cm": round(float(z_arr.max()), 2),
        "bytes": out_path.stat().st_size if out_path.is_file() else 0,
    }


def export_terrain_glb_stdlib(arch_name: str, field: Dict[str, Any], out_path: Path) -> dict:
    z_arr = field["z_cm"]
    r_arr = field["r_dirt"]
    g_arr = field["g_asphalt"]
    b_arr = field["b_wet"]
    a_arr = field["a_rubble"]

    nx, ny = GRID_NX, GRID_NY
    dx = SPAN_X_CM / (nx - 1)
    dy = SPAN_Y_CM / (ny - 1)

    pos_buf = bytearray()
    norm_buf = bytearray()
    uv_buf = bytearray()
    col_buf = bytearray()
    min_p = [1e9, 1e9, 1e9]
    max_p = [-1e9, -1e9, -1e9]

    for iy in range(ny):
        y_cm = -SPAN_Y_CM * 0.5 + iy * dy
        v = y_cm / METRIC_UV_SCALE_CM
        for ix in range(nx):
            x_cm = -SPAN_X_CM * 0.5 + ix * dx
            u = x_cm / METRIC_UV_SCALE_CM
            z_cm = float(z_arr[iy, ix])
            zl = float(z_arr[iy, max(0, ix - 1)])
            zr = float(z_arr[iy, min(nx - 1, ix + 1)])
            zd = float(z_arr[max(0, iy - 1), ix])
            zu = float(z_arr[min(ny - 1, iy + 1), ix])
            dzdx = (zr - zl) / (2.0 * dx)
            dzdy = (zu - zd) / (2.0 * dy)
            nx_u, ny_u, nz_u = -dzdx, -dzdy, 1.0
            nl = math.sqrt(nx_u * nx_u + ny_u * ny_u + nz_u * nz_u)
            gx, gy, gz = x_cm * 0.01, z_cm * 0.01, y_cm * 0.01
            pos_buf += struct.pack("<fff", gx, gy, gz)
            norm_buf += struct.pack("<fff", nx_u / nl, nz_u / nl, ny_u / nl)
            uv_buf += struct.pack("<ff", u, v)
            col_buf += struct.pack(
                "<BBBB",
                int(max(0, min(255, round(float(r_arr[iy, ix]) * 255)))),
                int(max(0, min(255, round(float(g_arr[iy, ix]) * 255)))),
                int(max(0, min(255, round(float(b_arr[iy, ix]) * 255)))),
                int(max(0, min(255, round(float(a_arr[iy, ix]) * 255)))),
            )
            min_p[0] = min(min_p[0], gx); max_p[0] = max(max_p[0], gx)
            min_p[1] = min(min_p[1], gy); max_p[1] = max(max_p[1], gy)
            min_p[2] = min(min_p[2], gz); max_p[2] = max(max_p[2], gz)

    idx_buf = bytearray()
    for iy in range(ny - 1):
        for ix in range(nx - 1):
            i0 = iy * nx + ix
            i1 = i0 + 1
            i2 = i0 + nx
            i3 = i2 + 1
            idx_buf += struct.pack("<III", i0, i2, i1)
            idx_buf += struct.pack("<III", i1, i2, i3)

    def pad4(b: bytearray) -> None:
        while len(b) % 4 != 0:
            b.append(0)

    bin_blob = bytearray()
    off_pos = len(bin_blob); bin_blob += pos_buf; pad4(bin_blob)
    off_norm = len(bin_blob); bin_blob += norm_buf; pad4(bin_blob)
    off_uv = len(bin_blob); bin_blob += uv_buf; pad4(bin_blob)
    off_col = len(bin_blob); bin_blob += col_buf; pad4(bin_blob)
    off_idx = len(bin_blob); bin_blob += idx_buf; pad4(bin_blob)

    mesh_name = f"SM_WW3_Terrain_{arch_name}"
    gltf = {
        "asset": {"version": "2.0", "generator": "WW3_RealWorldDEM"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0, "name": mesh_name}],
        "materials": [{"name": "M_WW3_CoH3_Terrain", "pbrMetallicRoughness": {"baseColorFactor": [0.42, 0.40, 0.34, 1.0], "metallicFactor": 0.0, "roughnessFactor": 0.9}}],
        "meshes": [{"name": mesh_name, "primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2, "COLOR_0": 3}, "indices": 4, "material": 0}]}],
        "buffers": [{"byteLength": len(bin_blob)}],
        "bufferViews": [
            {"buffer": 0, "byteOffset": off_pos, "byteLength": len(pos_buf), "target": 34962},
            {"buffer": 0, "byteOffset": off_norm, "byteLength": len(norm_buf), "target": 34962},
            {"buffer": 0, "byteOffset": off_uv, "byteLength": len(uv_buf), "target": 34962},
            {"buffer": 0, "byteOffset": off_col, "byteLength": len(col_buf), "target": 34962},
            {"buffer": 0, "byteOffset": off_idx, "byteLength": len(idx_buf), "target": 34963},
        ],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": nx * ny, "type": "VEC3", "min": min_p, "max": max_p},
            {"bufferView": 1, "componentType": 5126, "count": nx * ny, "type": "VEC3"},
            {"bufferView": 2, "componentType": 5126, "count": nx * ny, "type": "VEC2"},
            {"bufferView": 3, "componentType": 5121, "normalized": True, "count": nx * ny, "type": "VEC4"},
            {"bufferView": 4, "componentType": 5125, "count": (nx - 1) * (ny - 1) * 6, "type": "SCALAR"},
        ],
    }
    jb = json.dumps(gltf, separators=(",", ":")).encode("utf-8")
    while len(jb) % 4 != 0:
        jb += b" "
    tot = 12 + 8 + len(jb) + 8 + len(bin_blob)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    with open(out_path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, tot))
        f.write(struct.pack("<II", len(jb), 0x4E4F534A))
        f.write(jb)
        f.write(struct.pack("<II", len(bin_blob), 0x004E4942))
        f.write(bin_blob)

    return {
        "file": str(out_path),
        "dem_source": field["dem_source"],
        "has_water": field["has_water"],
        "min_z_cm": round(float(z_arr.min()), 2),
        "max_z_cm": round(float(z_arr.max()), 2),
        "bytes": out_path.stat().st_size,
    }


# ------------------------------------------------------------------------------
# Live OpenStreetMap Overpass API Query (Cached + Polite Pacing + Curated Merge)
# ------------------------------------------------------------------------------
def _clean_osm_name(tags: Dict[str, Any]) -> Optional[str]:
    name = tags.get("name:en") or tags.get("int_name") or tags.get("name")
    if not name or not isinstance(name, str):
        return None
    name = name.strip()
    if len(name) < 3 or len(name) > 48:
        return None
    # Keep names that contain at least 2 ASCII letters so UE UI/JSON renders cleanly
    if sum(1 for c in name if "a" <= c.lower() <= "z") < 2:
        return None
    return name


def fetch_osm_region_data(region_key: str, region_spec: Dict[str, Any], offline: bool = False) -> Dict[str, List[str]]:
    cache_file = CACHE_DIR / f"osm_{region_key}.json"
    if cache_file.is_file():
        try:
            return json.loads(cache_file.read_text(encoding="utf-8"))
        except Exception:
            pass

    places = list(region_spec["places"])
    roads = list(region_spec["roads"])
    landmarks = list(region_spec["landmarks"])

    if not offline and region_spec.get("query_osm", False):
        lat, lon = region_spec["lat"], region_spec["lon"]
        ql = (
            f"[out:json][timeout:8];"
            f"("
            f'node["place"~"suburb|village|town|neighbourhood|quarter|city_district"](around:14000,{lat},{lon});'
            f'way["highway"~"motorway|trunk|primary|secondary"]["name"](around:12000,{lat},{lon});'
            f'nwr["historic"~"castle|fort|citadel|monument"]["name"](around:14000,{lat},{lon});'
            f'nwr["amenity"~"place_of_worship|townhall"]["name"](around:10000,{lat},{lon});'
            f");out tags 60;"
        )
        try:
            data = urllib.parse.urlencode({"data": ql}).encode("utf-8")
            req = urllib.request.Request(
                "https://overpass-api.de/api/interpreter",
                data=data,
                headers={"User-Agent": "WW3AssetPipeline/1.0"},
            )
            with urllib.request.urlopen(req, timeout=8) as resp:
                if resp.status == 200:
                    payload = json.loads(resp.read().decode("utf-8", errors="ignore"))
                    live_places, live_roads, live_lm = [], [], []
                    for el in payload.get("elements", []):
                        tags = el.get("tags") or {}
                        nm = _clean_osm_name(tags)
                        if not nm:
                            continue
                        if "place" in tags and nm not in live_places:
                            live_places.append(nm)
                        elif "highway" in tags and nm not in live_roads:
                            live_roads.append(nm)
                        elif ("historic" in tags or "amenity" in tags) and nm not in live_lm:
                            live_lm.append(nm)
                    # Merge live Overpass names ahead of curated fallback while preserving diversity
                    if live_places:
                        places = list(dict.fromkeys(live_places[:6] + places))
                    if live_roads:
                        roads = list(dict.fromkeys(live_roads[:4] + roads))
                    if live_lm:
                        landmarks = list(dict.fromkeys(live_lm[:3] + landmarks))
            time.sleep(0.5)
        except Exception:
            pass

    out = {"places": places[:10], "roads": roads[:6], "landmarks": landmarks[:5]}
    CACHE_DIR.mkdir(parents=True, exist_ok=True)
    cache_file.write_text(json.dumps(out, indent=2, ensure_ascii=False), encoding="utf-8")
    return out


# ------------------------------------------------------------------------------
# Load All 98 Canonical + PagesMaps Entries
# ------------------------------------------------------------------------------
def load_all_maps() -> List[Dict[str, Any]]:
    manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    by_id: Dict[str, Dict[str, Any]] = {}
    ordered_ids: List[str] = []

    for mp in manifest.get("maps", []):
        mid = mp["id"]
        by_id[mid] = {
            "map_id": mid,
            "display_name": mp["name"],
            "theme": mp["theme"],
            "has_water": bool(mp.get("has_water", False)),
        }
        ordered_ids.append(mid)

    if CPP_PAGES_PATH.is_file():
        cpp = CPP_PAGES_PATH.read_text(encoding="utf-8")
        pat = r'\{\s*TEXT\("([^"]+)"\),\s*TEXT\("([^"]+)"\),\s*TEXT\("([^"]+)"\),\s*(\d+),\s*(\d+),\s*(true|false)\s*\}'
        for mid, mname, mtheme, _, _, mwater in re.findall(pat, cpp):
            if mid not in by_id:
                by_id[mid] = {
                    "map_id": mid,
                    "display_name": mname,
                    "theme": mtheme,
                    "has_water": (mwater == "true"),
                }
                ordered_ids.append(mid)

    return [by_id[mid] for mid in ordered_ids]


# ------------------------------------------------------------------------------
# District, Road Spine & Building Layout Generator (Strict Exclusion Zones)
# ------------------------------------------------------------------------------
def _dist_pt_to_poly(px: float, py: float, pts: Sequence[Sequence[float]]) -> float:
    best = 1e12
    for i in range(len(pts) - 1):
        ax, ay = pts[i]
        bx, by = pts[i + 1]
        vx, vy = bx - ax, by - ay
        l2 = vx * vx + vy * vy
        t = 0.0 if l2 < 1e-6 else max(0.0, min(1.0, ((px - ax) * vx + (py - ay) * vy) / l2))
        d = math.hypot(px - (ax + t * vx), py - (ay + t * vy))
        if d < best:
            best = d
    return best


def _is_valid_building_pos(
    bx: float,
    by: float,
    scale_cm: float,
    has_water: bool,
    road_spines: List[Dict[str, Any]],
    placed: List[Tuple[float, float, float]],
) -> bool:
    if abs(bx) > 19200.0 or abs(by) > 15200.0:
        return False
    # Strict Base0 (-11000,0 R=2400) and Base1 (+11000,0 R=2400) exclusion
    if math.hypot(bx + 11000.0, by) < 2650.0:
        return False
    if math.hypot(bx - 11000.0, by) < 2650.0:
        return False
    # Strict main road |Y| < 750 exclusion (buffered to 980)
    if abs(by) < 980.0:
        return False
    # Strict sea strait |X| < 2450 exclusion on water maps (buffered to 2700)
    if has_water and abs(bx) < 2700.0:
        return False
    # Keep clear of all road spines
    half_foot = scale_cm * 0.48
    for rs in road_spines:
        if _dist_pt_to_poly(bx, by, rs["points"]) < (rs["width_cm"] * 0.5 + half_foot + 140.0):
            return False
    # Keep clear of already placed buildings
    for ox, oy, os in placed:
        if math.hypot(bx - ox, by - oy) < 0.54 * (scale_cm + os):
            return False
    return True


def _seed_rng(map_id: str):
    import random
    h = int(hashlib.sha256(map_id.encode("utf-8")).hexdigest()[:16], 16)
    return random.Random(h)


def build_map_osm_json(
    map_info: Dict[str, Any],
    osm_cache: Dict[str, Dict[str, List[str]]],
) -> Dict[str, Any]:
    mid = map_info["map_id"]
    lat, lon, arch, biome, reg_key = MAP_GEO_SPECS[mid]
    has_water = bool(map_info["has_water"])
    # Ensure archetype matches water flag cleanly
    if has_water and not TERRAIN_ARCHETYPES[arch]["has_water"]:
        arch = "DniproUrban"
    elif not has_water and TERRAIN_ARCHETYPES[arch]["has_water"]:
        arch = "FuldaGap"

    rng = _seed_rng(mid)
    reg_spec = REGIONS[reg_key]
    osm_data = osm_cache[reg_key]
    places = list(osm_data["places"])
    roads = list(osm_data["roads"])
    landmarks = list(osm_data["landmarks"])

    town_names = []
    for nm in places:
        if nm not in town_names:
            town_names.append(nm)
    while len(town_names) < 6:
        town_names.append(f"{reg_key.title()} Sector {len(town_names) + 1}")
    town_names = town_names[:6]

    # Road spines (always includes main E-W spine through bases and center)
    r0 = roads[0] if len(roads) > 0 else "Main Theater Highway"
    r1 = roads[1] if len(roads) > 1 else "Northern Bypass Road"
    r2 = roads[2] if len(roads) > 2 else "Southern Supply Avenue"
    r3 = roads[3] if len(roads) > 3 else "West Ring Boulevard"
    r4 = roads[4] if len(roads) > 4 else "East Industrial Spur"

    road_spines = [
        {"name": r0, "width_cm": 680.0, "points": [[-16500.0, 0.0], [-11000.0, 0.0], [0.0, 0.0], [11000.0, 0.0], [16500.0, 0.0]]},
        {"name": r1, "width_cm": 420.0, "points": [[-11000.0, 0.0], [-8200.0, 6600.0], [0.0, 6900.0], [8200.0, 6600.0], [11000.0, 0.0]]},
        {"name": r2, "width_cm": 420.0, "points": [[-11000.0, 0.0], [-8200.0, -6600.0], [0.0, -6900.0], [8200.0, -6600.0], [11000.0, 0.0]]},
        {"name": r3, "width_cm": 360.0, "points": [[-8200.0, -11200.0], [-8200.0, -6600.0], [-8200.0, 6600.0], [-8200.0, 11200.0]]},
        {"name": r4, "width_cm": 360.0, "points": [[8200.0, -11200.0], [8200.0, -6600.0], [8200.0, 6600.0], [8200.0, 11200.0]]},
    ]

    # Choose 7-8 district anchors cleanly inside street blocks, away from bases, main road, and water strait
    is_urban = (map_info["theme"] == "urban" or mid in ("downtown_metro", "dnipro", "aleppo", "gaza", "bosphorus", "emirates"))
    is_port = (has_water and ("port" in mid or "harbour" in mid or "panama" in mid or "gibraltar" in mid or "hormuz" in mid or "suez" in mid or "alcatraz" in mid))

    candidate_anchors = [
        (-5200.0,  3100.0, 1950.0,  0.0, "urban" if is_urban else "suburb"),
        ( 5200.0,  3100.0, 1950.0,  0.0, "urban" if is_urban else "suburb"),
        (-5200.0, -3100.0, 1950.0,  0.0, "port" if is_port else "village"),
        ( 5200.0, -3100.0, 1950.0,  0.0, "industrial"),
        (-14600.0,  4600.0, 1950.0,  0.0, "suburb"),
        ( 14600.0, -4600.0, 1950.0,  0.0, "village"),
        (-4800.0,  9400.0, 1750.0,  0.0, "landmark"),
        ( 4800.0, -9400.0, 1750.0,  0.0, "landmark"),
    ]

    civil_meshes = reg_spec["civil_meshes"]
    lm_meshes = reg_spec["landmark_meshes"]

    placed_global: List[Tuple[float, float, float]] = []
    districts: List[Dict[str, Any]] = []

    selected_anchors = candidate_anchors if is_urban else (candidate_anchors[:6] + candidate_anchors[6:8])

    place_idx = 0
    lm_idx = 0

    for d_idx, (dx, dy, rad, dyaw, kind) in enumerate(selected_anchors):
        if kind == "landmark":
            d_name = landmarks[lm_idx % len(landmarks)]
            lm_idx += 1
        else:
            d_name = places[place_idx % len(places)]
            if d_idx >= len(places):
                d_name = f"{d_name} Quarter"
            place_idx += 1

        buildings: List[Dict[str, Any]] = []
        if kind == "landmark":
            lm_mesh = lm_meshes[(d_idx + lm_idx) % len(lm_meshes)]
            lm_scale = 1520.0 if lm_mesh in ("landmark_fortress", "landmark_mosque", "landmark_cathedral") else 1360.0
            # Place primary landmark + 2-3 contextual support structures
            offsets = [(0.0, 0.0, lm_mesh, lm_scale)]
            support_mesh = "urban_midrise" if is_urban else civil_meshes[0]
            offsets.extend([
                (-1150.0, 550.0, support_mesh, 960.0),
                ( 1150.0, -550.0, support_mesh, 940.0),
                ( 1050.0, 650.0, civil_meshes[-1], 1020.0),
            ])
            rad_yaw = math.radians(dyaw)
            cos_y, sin_y = math.cos(rad_yaw), math.sin(rad_yaw)
            for ox, oy, mkey, sc in offsets:
                wx = dx + ox * cos_y - oy * sin_y
                wy = dy + ox * sin_y + oy * cos_y
                if _is_valid_building_pos(wx, wy, sc, has_water, road_spines, placed_global):
                    placed_global.append((wx, wy, sc))
                    buildings.append({
                        "mesh": mkey,
                        "x": round(wx, 1),
                        "y": round(wy, 1),
                        "yaw": round(dyaw + rng.choice([0.0, 90.0]), 1),
                        "scale_cm": round(sc, 1),
                    })
        else:
            # Street grid block around (dx, dy)
            cols = 3
            rows = 3 if is_urban else 2
            step_x = 1380.0
            step_y = 1360.0
            rad_yaw = math.radians(dyaw)
            cos_y, sin_y = math.cos(rad_yaw), math.sin(rad_yaw)
            for r in range(rows):
                for c in range(cols):
                    gx = (c - (cols - 1) * 0.5) * step_x + rng.uniform(-70.0, 70.0)
                    gy = (r - (rows - 1) * 0.5) * step_y + rng.uniform(-70.0, 70.0)
                    wx = dx + gx * cos_y - gy * sin_y
                    wy = dy + gx * sin_y + gy * cos_y

                    if kind == "industrial":
                        mkey = "industrial_depot" if (r + c) % 2 == 0 else "urban_midrise"
                        sc = rng.uniform(1120.0, 1360.0) if mkey == "industrial_depot" else rng.uniform(920.0, 1080.0)
                    elif kind == "port":
                        mkey = "landmark_port_crane" if (r == 0 and c == 1) else ("industrial_depot" if c == 0 else civil_meshes[0])
                        sc = 1420.0 if mkey == "landmark_port_crane" else rng.uniform(960.0, 1180.0)
                    elif kind == "urban":
                        mkey = "urban_midrise" if (r + c) % 3 != 2 else civil_meshes[1]
                        sc = rng.uniform(960.0, 1220.0)
                    elif kind == "suburb":
                        mkey = "suburb_house" if "suburb_house" in civil_meshes else civil_meshes[0]
                        sc = rng.uniform(840.0, 980.0)
                    else:
                        mkey = "village_villa" if "village_villa" in civil_meshes else civil_meshes[0]
                        sc = rng.uniform(880.0, 1040.0)

                    if _is_valid_building_pos(wx, wy, sc, has_water, road_spines, placed_global):
                        placed_global.append((wx, wy, sc))
                        buildings.append({
                            "mesh": mkey,
                            "x": round(wx, 1),
                            "y": round(wy, 1),
                            "yaw": round((dyaw + rng.choice([0.0, 90.0, 180.0, 270.0])) % 360.0, 1),
                            "scale_cm": round(sc, 1),
                        })

        if buildings:
            districts.append({
                "name": d_name,
                "kind": kind,
                "x": round(dx, 1),
                "y": round(dy, 1),
                "radius": round(rad, 1),
                "yaw": round(dyaw, 1),
                "buildings": buildings,
            })

    # Ensure total buildings is strictly within [25, 55] without exceeding 8 districts
    total_b = sum(len(d["buildings"]) for d in districts)
    if total_b < 28:
        for dist in districts:
            if dist["kind"] == "landmark":
                continue
            dx_d, dy_d = dist["x"], dist["y"]
            for ox, oy in [(-1400.0, -1400.0), (1400.0, 1400.0), (-1400.0, 1400.0), (1400.0, -1400.0)]:
                if sum(len(d["buildings"]) for d in districts) >= 34:
                    break
                wx, wy = dx_d + ox, dy_d + oy
                mkey = civil_meshes[0]
                sc = 920.0
                if _is_valid_building_pos(wx, wy, sc, has_water, road_spines, placed_global):
                    placed_global.append((wx, wy, sc))
                    dist["buildings"].append({
                        "mesh": mkey, "x": round(wx, 1), "y": round(wy, 1),
                        "yaw": float(rng.choice([0.0, 90.0, 180.0])), "scale_cm": sc,
                    })

    # Trim if > 55
    while sum(len(d["buildings"]) for d in districts) > 55:
        longest = max(districts, key=lambda d: len(d["buildings"]) if d["kind"] != "landmark" else 0)
        if len(longest["buildings"]) > 1:
            longest["buildings"].pop()
        else:
            break

    return {
        "map_id": mid,
        "display_name": map_info["display_name"],
        "lat": round(lat, 4),
        "lon": round(lon, 4),
        "terrain_archetype": arch,
        "biome": biome,
        "has_water": has_water,
        "minimap_asset": f"/Game/UI/Minimap/T_Minimap_{mid}",
        "town_names": town_names,
        "districts": districts,
        "road_spines": road_spines,
    }


# ------------------------------------------------------------------------------
# Fast Vectorized 512x512 Topographic + Satellite-Style Minimap Renderer
# ------------------------------------------------------------------------------
BIOME_PALETTES: Dict[str, Tuple[Tuple[float, float, float], Tuple[float, float, float], Tuple[float, float, float]]] = {
    # (low_rgb, mid_rgb, high_rgb)
    "coastal_desert":       ((168, 146, 108), (154, 128, 92),  (132, 114, 96)),
    "desert_oasis":         ((174, 152, 112), (146, 130, 88),  (134, 116, 94)),
    "desert_dunes":         ((188, 158, 108), (172, 140, 94),  (148, 122, 88)),
    "desert_canal":         ((166, 144, 106), (148, 128, 92),  (126, 112, 92)),
    "desert_river":         ((162, 140, 102), (134, 124, 86),  (126, 110, 90)),
    "desert_marsh":         ((118, 128, 86),  (138, 126, 90),  (124, 112, 94)),
    "desert_oilfield":      ((158, 138, 104), (136, 118, 90),  (118, 106, 92)),
    "desert_escarpment":    ((160, 134, 98),  (142, 118, 88),  (124, 112, 102)),
    "desert_plateau":       ((164, 140, 104), (144, 120, 92),  (130, 118, 106)),
    "arctic_tundra":        ((152, 162, 170), (186, 194, 202), (214, 220, 226)),
    "boreal_taiga":         (( 92, 114,  86), (134, 148, 132), (192, 202, 208)),
    "snow_ridge":           ((130, 140, 146), (178, 186, 194), (218, 224, 230)),
    "alpine_mountain":      ((116, 112,  92), (134, 126, 114), (196, 198, 204)),
    "alpine_valley":        (( 96, 118,  78), (128, 124, 108), (194, 198, 204)),
    "alpine_lake":          ((104, 116,  90), (132, 126, 112), (198, 202, 208)),
    "levant_mountain":      ((136, 124,  92), (140, 128, 104), (168, 160, 146)),
    "fortified_valley":     (( 88, 114,  70), (112, 116,  86), (144, 142, 132)),
    "fortified_mountain":   (( 92, 112,  76), (122, 122, 102), (164, 166, 170)),
    "urban_river":          (( 92, 116,  76), (116, 118, 114), (136, 136, 134)),
    "urban_levant":         ((148, 134, 108), (134, 124, 108), (146, 138, 126)),
    "urban_metro":          ((104, 108, 112), (118, 122, 126), (138, 140, 144)),
    "temperate_forest":     (( 78, 108,  62), ( 94, 116,  74), (128, 128, 108)),
    "baltic_corridor":      (( 80, 112,  66), ( 98, 118,  76), (126, 126, 104)),
    "temperate_river":      (( 84, 114,  68), (104, 116,  80), (132, 126, 108)),
    "temperate_lake":       (( 82, 112,  66), (102, 116,  78), (130, 128, 110)),
    "temperate_coast":      (( 82, 112,  68), (108, 118,  84), (138, 136, 122)),
    "temperate_gorge":      (( 76, 106,  64), (106, 114,  86), (148, 146, 136)),
    "steppe_coast":         ((120, 124,  82), (132, 124,  88), (140, 132, 112)),
    "steppe_river":         ((104, 116,  72), (126, 122,  84), (138, 130, 110)),
    "steppe_plains":        ((106, 118,  72), (128, 124,  86), (138, 132, 112)),
    "coastal_subtropical":  (( 82, 118,  68), (104, 122,  80), (138, 138, 124)),
    "tropical_coast":       (( 76, 122,  68), (102, 126,  78), (136, 134, 116)),
    "tropical_atoll":       ((168, 158, 124), ( 92, 128,  76), (132, 134, 120)),
    "tropical_canal":       (( 74, 118,  66), ( 98, 124,  76), (132, 132, 118)),
    "mediterranean_strait": ((118, 124,  84), (134, 128,  98), (156, 150, 136)),
    "mediterranean_coast":  ((124, 126,  86), (138, 130, 102), (160, 154, 140)),
    "mediterranean_rock":   ((122, 124,  88), (146, 140, 124), (176, 172, 162)),
    "coastal_bay":          (( 94, 114,  82), (124, 124, 112), (152, 150, 144)),
    "temperate_harbor":     (( 84, 114,  72), (108, 118,  90), (140, 138, 128)),
}


def render_minimap_512(
    osm_spec: Dict[str, Any],
    field: Dict[str, Any],
    out_path: Path,
) -> dict:
    sz = MINIMAP_SIZE
    z_grid = field["z_cm"]
    has_water = bool(osm_spec["has_water"])
    biome = osm_spec["biome"]
    low_c, mid_c, high_c = BIOME_PALETTES.get(biome, BIOME_PALETTES["temperate_forest"])

    # Map minimap pixel grid (-18000..+18000 cm) onto terrain grid (-28000..+28000 x -22000..+22000)
    half = MINIMAP_EXTENT_CM * 0.5
    coords = np.linspace(-half, half, sz, dtype=np.float32)
    mx, my = np.meshgrid(coords, coords)

    gx = np.clip((mx + SPAN_X_CM * 0.5) / SPAN_X_CM * (GRID_NX - 1), 0.0, GRID_NX - 1.001)
    gy = np.clip((my + SPAN_Y_CM * 0.5) / SPAN_Y_CM * (GRID_NY - 1), 0.0, GRID_NY - 1.001)
    x0 = np.floor(gx).astype(np.int32)
    y0 = np.floor(gy).astype(np.int32)
    x1 = np.minimum(GRID_NX - 1, x0 + 1)
    y1 = np.minimum(GRID_NY - 1, y0 + 1)
    fx = gx - x0
    fy = gy - y0

    z = (
        z_grid[y0, x0] * (1 - fx) * (1 - fy)
        + z_grid[y0, x1] * fx * (1 - fy)
        + z_grid[y1, x0] * (1 - fx) * fy
        + z_grid[y1, x1] * fx * fy
    )

    # Hillshade from NW sun
    dzdx = np.gradient(z, axis=1) / (MINIMAP_EXTENT_CM / sz)
    dzdy = np.gradient(z, axis=0) / (MINIMAP_EXTENT_CM / sz)
    nx_s, ny_s, nz_s = -dzdx, -dzdy, 1.0
    nl = np.sqrt(nx_s * nx_s + ny_s * ny_s + 1.0)
    shade = np.clip((nx_s * 0.58 + ny_s * (-0.52) + 0.62) / nl * 0.98 + 0.36, 0.38, 1.24)

    # Satellite elevation color ramp
    elev01 = np.clip((z - 25.0) / 420.0, 0.0, 1.0)
    t_lo = np.clip(elev01 * 2.0, 0.0, 1.0)
    t_hi = np.clip((elev01 - 0.5) * 2.0, 0.0, 1.0)
    cr = np.where(elev01 < 0.5, low_c[0] * (1 - t_lo) + mid_c[0] * t_lo, mid_c[0] * (1 - t_hi) + high_c[0] * t_hi)
    cg = np.where(elev01 < 0.5, low_c[1] * (1 - t_lo) + mid_c[1] * t_lo, mid_c[1] * (1 - t_hi) + high_c[1] * t_hi)
    cb = np.where(elev01 < 0.5, low_c[2] * (1 - t_lo) + mid_c[2] * t_lo, mid_c[2] * (1 - t_hi) + high_c[2] * t_hi)

    # Topographic contour lines every 45 cm
    contour = (np.abs((z % 45.0) - 22.5) > 20.6) & (z > 10.0)
    shade = np.where(contour, shade * 0.87, shade)

    # Bathymetric water channel if has_water
    if has_water:
        water_mask = z < 4.0
        shallow = np.clip((4.0 - z) / 140.0, 0.0, 1.0)
        wr = 52.0 * (1 - shallow) + 22.0 * shallow
        wg = 108.0 * (1 - shallow) + 64.0 * shallow
        wb = 136.0 * (1 - shallow) + 104.0 * shallow
        cr = np.where(water_mask, wr, cr)
        cg = np.where(water_mask, wg, cg)
        cb = np.where(water_mask, wb, cb)
        shade = np.where(water_mask, 0.92, shade)

    # Road spines
    road_dist = np.full_like(mx, 1e9)
    main_dist = np.full_like(mx, 1e9)
    for idx, rs in enumerate(osm_spec["road_spines"]):
        pts = rs["points"]
        hw = rs["width_cm"] * 0.48
        for i in range(len(pts) - 1):
            d = _dist_seg_np(mx, my, pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1]) - hw
            road_dist = np.minimum(road_dist, d)
            if idx == 0:
                main_dist = np.minimum(main_dist, abs(d + hw))

    road_edge = np.clip(1.0 - np.maximum(0.0, road_dist) / 110.0, 0.0, 1.0)
    road_fill = np.clip(1.0 - np.maximum(0.0, road_dist + 40.0) / 70.0, 0.0, 1.0)
    cr = cr * (1 - road_edge * 0.4) + 38.0 * (road_edge * 0.4)
    cg = cg * (1 - road_edge * 0.4) + 36.0 * (road_edge * 0.4)
    cb = cb * (1 - road_edge * 0.4) + 34.0 * (road_edge * 0.4)
    cr = cr * (1 - road_fill * 0.85) + 86.0 * (road_fill * 0.85)
    cg = cg * (1 - road_fill * 0.85) + 84.0 * (road_fill * 0.85)
    cb = cb * (1 - road_fill * 0.85) + 80.0 * (road_fill * 0.85)
    dash = (main_dist < 42.0) & (((mx / 420.0).astype(np.int32) % 2) == 0)
    cr = np.where(dash, 178.0, cr)
    cg = np.where(dash, 152.0, cg)
    cb = np.where(dash, 80.0, cb)

    # Base pads at (-11000,0) and (+11000,0)
    b0 = (np.abs(mx + 11000.0) < 1100.0) & (np.abs(my) < 850.0)
    b1 = (np.abs(mx - 11000.0) < 1100.0) & (np.abs(my) < 850.0)
    cr = np.where(b0 | b1, 102.0, cr)
    cg = np.where(b0 | b1, 100.0, cg)
    cb = np.where(b0 | b1, 96.0, cb)

    # Neighborhood buildings + shadows + landmark accents
    px_per_cm = sz / MINIMAP_EXTENT_CM
    for dist in osm_spec["districts"]:
        for b in dist["buildings"]:
            bx, by, sc = float(b["x"]), float(b["y"]), float(b["scale_cm"])
            is_lm = b["mesh"].startswith("landmark_")
            half_b = max(180.0, sc * 0.36)
            ix_min = max(0, int((bx - half_b + half) * px_per_cm) - 2)
            ix_max = min(sz, int((bx + half_b + half) * px_per_cm) + 3)
            iy_min = max(0, int((by - half_b + half) * px_per_cm) - 2)
            iy_max = min(sz, int((by + half_b + half) * px_per_cm) + 3)
            if ix_max <= ix_min or iy_max <= iy_min:
                continue
            sub_x = mx[iy_min:iy_max, ix_min:ix_max]
            sub_y = my[iy_min:iy_max, ix_min:ix_max]
            shadow = (np.abs(sub_x - (bx + 95.0)) < half_b) & (np.abs(sub_y - (by + 95.0)) < half_b)
            roof = (np.abs(sub_x - bx) < half_b) & (np.abs(sub_y - by) < half_b)
            cr[iy_min:iy_max, ix_min:ix_max] = np.where(shadow, cr[iy_min:iy_max, ix_min:ix_max] * 0.45, cr[iy_min:iy_max, ix_min:ix_max])
            cg[iy_min:iy_max, ix_min:ix_max] = np.where(shadow, cg[iy_min:iy_max, ix_min:ix_max] * 0.45, cg[iy_min:iy_max, ix_min:ix_max])
            cb[iy_min:iy_max, ix_min:ix_max] = np.where(shadow, cb[iy_min:iy_max, ix_min:ix_max] * 0.45, cb[iy_min:iy_max, ix_min:ix_max])
            rc, gc, bc = (186.0, 146.0, 96.0) if is_lm else (154.0, 148.0, 138.0)
            cr[iy_min:iy_max, ix_min:ix_max] = np.where(roof, rc, cr[iy_min:iy_max, ix_min:ix_max])
            cg[iy_min:iy_max, ix_min:ix_max] = np.where(roof, gc, cg[iy_min:iy_max, ix_min:ix_max])
            cb[iy_min:iy_max, ix_min:ix_max] = np.where(roof, bc, cb[iy_min:iy_max, ix_min:ix_max])

    rgb = np.stack(
        [
            np.clip(cr * shade, 18, 226).astype(np.uint8),
            np.clip(cg * shade, 18, 222).astype(np.uint8),
            np.clip(cb * shade, 16, 216).astype(np.uint8),
        ],
        axis=-1,
    )
    encode_png_rgb(out_path, rgb)
    return {"file": str(out_path), "bytes": out_path.stat().st_size}


# ------------------------------------------------------------------------------
# Main Pipeline Runner
# ------------------------------------------------------------------------------
def parse_args() -> argparse.Namespace:
    raw = sys.argv
    if "--" in raw:
        argv = raw[raw.index("--") + 1 :]
    elif raw and "blender" in Path(raw[0]).name.lower():
        argv = []
    else:
        argv = raw[1:]
    p = argparse.ArgumentParser(description="Build real-world OSM/DEM maps, 12 terrain GLBs, and minimaps.")
    p.add_argument("--offline", action="store_true", help="Skip live Overpass queries (use cached/curated).")
    p.add_argument("--skip-terrains", action="store_true", help="Skip terrain GLB export.")
    p.add_argument("--skip-minimaps", action="store_true", help="Skip minimap PNG export.")
    return p.parse_args(argv)


def main() -> int:
    args = parse_args()
    t0 = time.time()

    has_bpy = False
    try:
        import bpy  # noqa: F401
        has_bpy = True
    except Exception:
        has_bpy = False

    print(f"[WW3 OSM/DEM] Starting pipeline (bpy={has_bpy}, offline={args.offline})...")
    maps = load_all_maps()
    print(f"[WW3 OSM/DEM] Loaded {len(maps)} unique map specs (manifest + PagesMaps).")

    # Verify all maps exist in MAP_GEO_SPECS
    missing_geo = [m["map_id"] for m in maps if m["map_id"] not in MAP_GEO_SPECS]
    if missing_geo:
        raise RuntimeError(f"Missing MAP_GEO_SPECS entries for: {missing_geo}")

    # 1. Build 12 Real-DEM Terrain Fields & Export GLBs
    fields: Dict[str, Dict[str, Any]] = {}
    terrain_reports: Dict[str, Any] = {}
    for arch_name in TERRAIN_ARCHETYPES:
        field = sculpt_archetype_terrain(arch_name)
        fields[arch_name] = field
        if not args.skip_terrains:
            glb_path = OUT_TERRAINS_DIR / f"SM_WW3_Terrain_{arch_name}.glb"
            if has_bpy:
                rep = export_terrain_glb_blender(arch_name, field, glb_path)
            else:
                rep = export_terrain_glb_stdlib(arch_name, field, glb_path)
            terrain_reports[arch_name] = rep
            print(f"  [Terrain] {arch_name:15s} -> {glb_path.name} ({rep['bytes']:,} B, z=[{rep['min_z_cm']}, {rep['max_z_cm']}], {rep['dem_source']})")

    # 2. Fetch Live OSM Overpass Data for All Regions (cached + 0.5s pacing)
    osm_cache: Dict[str, Dict[str, List[str]]] = {}
    for rkey, rspec in REGIONS.items():
        osm_cache[rkey] = fetch_osm_region_data(rkey, rspec, offline=args.offline)
    print(f"[WW3 OSM/DEM] Prepared OSM place/road/landmark datasets for {len(osm_cache)} regions.")

    # 3. Generate per-map _osm.json + 512x512 Minimap PNGs
    OUT_MAPS_DIR.mkdir(parents=True, exist_ok=True)
    OUT_MINIMAPS_DIR.mkdir(parents=True, exist_ok=True)

    json_count = 0
    minimap_count = 0
    violations = []

    for mp in maps:
        osm_spec = build_map_osm_json(mp, osm_cache)
        mid = osm_spec["map_id"]
        json_path = OUT_MAPS_DIR / f"{mid}_osm.json"
        json_path.write_text(json.dumps(osm_spec, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        json_count += 1

        # Strict self-audit
        b_cnt = sum(len(d["buildings"]) for d in osm_spec["districts"])
        if not (25 <= b_cnt <= 55):
            violations.append(f"{mid}: building_count={b_cnt}")
        for d in osm_spec["districts"]:
            for b in d["buildings"]:
                bx, by = b["x"], b["y"]
                if math.hypot(bx + 11000.0, by) < 2400.0 or math.hypot(bx - 11000.0, by) < 2400.0:
                    violations.append(f"{mid}: building in base ({bx},{by})")
                if abs(by) < 750.0:
                    violations.append(f"{mid}: building in main road ({bx},{by})")
                if osm_spec["has_water"] and abs(bx) < 2450.0:
                    violations.append(f"{mid}: building in sea strait ({bx},{by})")

        if not args.skip_minimaps:
            arch = osm_spec["terrain_archetype"]
            mm_path = OUT_MINIMAPS_DIR / f"T_Minimap_{mid}.png"
            render_minimap_512(osm_spec, fields[arch], mm_path)
            minimap_count += 1

    if violations:
        raise RuntimeError(f"OSM validation violations: {violations[:10]}")

    summary = {
        "maps_total": len(maps),
        "osm_jsons_written": json_count,
        "terrains_exported": len(terrain_reports),
        "minimaps_exported": minimap_count,
        "elapsed_sec": round(time.time() - t0, 2),
        "terrains": terrain_reports,
    }
    report_path = CACHE_DIR.parent / "osm_dem_build_report.json"
    report_path.parent.mkdir(parents=True, exist_ok=True)
    report_path.write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(f"[WW3 OSM/DEM] DONE in {summary['elapsed_sec']}s: {json_count} OSM JSONs, {len(terrain_reports)} terrains, {minimap_count} minimaps.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
