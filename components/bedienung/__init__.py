# Bedienlogik der Kaffeemühle als ESPHome-Komponente, damit die YAML-Datei ohne
# zusätzliche Dateien auskommt. Stellt die Klasse Bedienung und das Objekt
# "bedienung" für die Lambdas bereit. In der YAML einfach "bedienung:" eintragen.
import esphome.codegen as cg
import esphome.config_validation as cv

CODEOWNERS = []
CONFIG_SCHEMA = cv.Schema({})


async def to_code(config):
    cg.add_global(cg.RawStatement('#include "esphome/components/bedienung/bedienung.h"'))
