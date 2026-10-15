"""Track existing imported points independently of Blender vertex order."""

NAME = ".rs_source_vertex"


def capture(obj, record):
    if NAME in obj.data.attributes:
        return False
    attribute = obj.data.attributes.new(NAME, "INT", "POINT")
    attribute.data.foreach_set("value", range(len(obj.data.vertices)))
    record["identity"] = NAME
    return True


def read(obj, record, duplicates=False):
    attribute = obj.data.attributes.get(record["identity"])
    count = len(record["positions"])
    if (attribute is None or attribute.domain != "POINT" or attribute.data_type != "INT" or
            len(attribute.data) != len(obj.data.vertices) or
            (not duplicates and len(attribute.data) > count)):
        return None
    values = [item.value for item in attribute.data]
    return (values if (duplicates or len(set(values)) == len(values)) and
            all(0 <= value < count for value in values) else None)


def in_order(obj, record):
    return ("identity" not in record or
            read(obj, record) == list(range(len(record["positions"]))))
