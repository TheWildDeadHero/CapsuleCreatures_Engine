"""!The upgrade steps, one module per schema kind (D-41; see tools/migrations/__init__.py).

A release that raises a kind's version adds its step to that kind's module here (map.py for capsule.map, created
with the kind's first step), named after the versions it joins:

    from migrations import Json, StepContext, step

    ## The release that introduced capsule.map/3.
    RELEASE = "2026.12.01.0600"


    @step("capsule.map", 2, RELEASE, "Layers name their background explicitly.")
    def map_2_to_3(data: Json, context: StepContext) -> Json:
       for layer in data.get("layers", []):
          layer.setdefault("background", layer.pop("bg", 0))
       data["schema"] = "capsule.map/3"
       return data

The first public release (2026.10.31.1347) is the oldest release a project can be upgraded from; formats from
before it were never released and have no steps.
"""
