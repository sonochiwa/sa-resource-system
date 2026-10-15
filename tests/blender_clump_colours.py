"""Check colour stream edits, shared-corner guards and failure restoration."""

import copy
import importlib
from pathlib import Path
import struct
import sys
from types import SimpleNamespace as Item
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_ped_parts import ADDON_MODULE

colours = importlib.import_module(ADDON_MODULE + '.clump_colours')


class Layers(list):
    active_color_index = 0
    render_color_index = 0

    @property
    def active_color(self):
        return self[self.active_color_index] if self else None

    def __getitem__(self, key):
        if isinstance(key, str):
            return next(layer for layer in self if layer.name == key)
        return super().__getitem__(key)


class ColourTests(unittest.TestCase):
    def setUp(self):
        self.layer = Item(name='Color', domain='CORNER', data_type='FLOAT_COLOR',
                          data=[Item(color=[.1, .2, .3, 1.]) for _ in range(3)])
        self.obj = Item(data=Item(color_attributes=Layers([self.layer]),
                                 vertices=[None, None],
                                 loops=[Item(vertex_index=i) for i in (0, 0, 1)]))
        self.record = {'accessor': 0, 'vertices': [2, 0], 'colours': colours.snapshot(self.obj)}
        self.document = {'accessors': [{'count': 3}, {'count': 3, 'componentType': 5126,
                          'type': 'VEC4', 'bufferView': 0, 'byteOffset': 4}],
                         'meshes': [{'primitives': [{'attributes': {'POSITION': 0, 'COLOR_0': 1}}]}],
                         'bufferViews': [{'byteOffset': 4, 'byteStride': 24}]}

    def edit(self, value):
        for item in self.layer.data[:2]:
            item.color = list(value)

    def test_unchanged_colours_leave_original_bytes(self):
        self.assertEqual(colours.changes(self.obj, self.record, self.document), {})

    def test_consistent_corners_map_to_original_point(self):
        self.edit([.25, .5, .75, .125])
        self.assertEqual(colours.changes(self.obj, self.record, self.document),
                         {'accessor': 1, 'values': {2: [.25, .5, .75, .125]}})

    def test_conflicting_corners_fall_back(self):
        self.layer.data[0].color = [1, 1, 1, 1]
        self.assertIsNone(colours.changes(self.obj, self.record, self.document))

    def test_point_domain_uses_retained_vertex_mapping(self):
        self.layer.domain = 'POINT'
        self.layer.data.pop()
        self.record['colours'] = colours.snapshot(self.obj)
        self.layer.data[0].color = [1, 0, 0, 1]
        self.assertEqual(colours.changes(self.obj, self.record, self.document)['values'],
                         {2: [1, 0, 0, 1]})

    def test_changed_night_layer_does_not_pass_day_colour_guard(self):
        self.layer.name = '_NIGHT_COLOR'
        self.record['colours'] = colours.snapshot(self.obj)
        self.edit([1, 0, 0, 1])
        self.assertIsNone(colours.changes(self.obj, self.record, self.document))

    def test_added_or_renamed_layer_does_not_pass(self):
        self.obj.data.color_attributes.append(copy.deepcopy(self.layer))
        self.assertIsNone(colours.changes(self.obj, self.record, self.document))

    def test_distinct_material_colour_streams_do_not_pass(self):
        primitive = {'attributes': {'POSITION': 0, 'COLOR_0': 2}}
        self.document['meshes'][0]['primitives'].append(primitive)
        self.edit([1, 0, 0, 1])
        self.assertIsNone(colours.changes(self.obj, self.record, self.document))

    def test_missing_source_colour_stream_does_not_pass(self):
        del self.document['meshes'][0]['primitives'][0]['attributes']['COLOR_0']
        self.edit([1, 0, 0, 1])
        self.assertIsNone(colours.changes(self.obj, self.record, self.document))

    def test_colour_accessor_shared_with_other_semantics_does_not_pass(self):
        self.document['meshes'][0]['primitives'][0]['attributes']['NORMAL'] = 1
        self.edit([1, 0, 0, 1])
        self.assertIsNone(colours.changes(self.obj, self.record, self.document))

    def test_distinct_accessor_alias_cannot_change_other_stream_bytes(self):
        self.document['accessors'].append(copy.deepcopy(self.document['accessors'][1]))
        self.edit([1, 0, 0, 1])
        self.assertIsNone(colours.changes(self.obj, self.record, self.document))

    def test_adjacent_interleaved_stream_remains_editable(self):
        self.document['bufferViews'][0]['byteStride'] = 32
        other = copy.deepcopy(self.document['accessors'][1])
        other.update(byteOffset=20, type='VEC3')
        self.document['accessors'].append(other)
        self.edit([1, 0, 0, 1])
        self.assertEqual(colours.changes(self.obj, self.record, self.document)['values'],
                         {2: [1, 0, 0, 1]})

    def test_overlap_through_a_different_buffer_view_cannot_pass(self):
        self.document['bufferViews'].append({'byteOffset': 8, 'byteStride': 24})
        other = copy.deepcopy(self.document['accessors'][1])
        other.update(bufferView=1, byteOffset=0)
        self.document['accessors'].append(other)
        self.edit([1, 0, 0, 1])
        self.assertIsNone(colours.changes(self.obj, self.record, self.document))

    def test_stride_overlap_decision_matches_independent_occupied_bytes(self):
        for stride in (16, 20, 24, 32):
            for step in (12, 16, 24):
                for offset in range(0, 65, 4):
                    for count in (1, 2, 3):
                        document = {'bufferViews': [{'byteStride': stride}, {'byteStride': step}],
                                    'accessors': [{'bufferView': 0, 'componentType': 5126,
                                                   'type': 'VEC4', 'count': count},
                                                  {'bufferView': 1, 'byteOffset': offset,
                                                   'componentType': 5126, 'type': 'VEC3', 'count': 3}]}
                        left = {i for row in range(count) for i in range(row*stride, row*stride+16)}
                        right = {i for row in range(3) for i in range(offset+row*step, offset+row*step+12)}
                        self.assertEqual(colours.isolated(document, 0), not bool(left & right),
                                         (stride, step, offset, count))

    def test_rgb_stream_cannot_store_authored_alpha(self):
        self.document['accessors'][1]['type'] = 'VEC3'
        self.edit([.2, .3, .4, .5])
        self.assertIsNone(colours.changes(self.obj, self.record, self.document))

    def test_invalid_colours_raise_without_changing_source(self):
        for value in (float('nan'), float('inf'), -.1, 1.1):
            self.edit([value, 0, 0, 1])
            with self.assertRaisesRegex(ValueError, 'finite values'):
                colours.changes(self.obj, self.record, self.document)

    def test_baseline_failure_restores_authored_colours(self):
        self.edit([.25, .5, .75, .125])
        current = colours.snapshot(self.obj)
        edits = colours.changes(self.obj, self.record, self.document)
        with self.assertRaisesRegex(RuntimeError, 'own failure'):
            with colours.baseline(self.obj, self.record, edits):
                self.assertEqual(colours.snapshot(self.obj), self.record['colours'])
                raise RuntimeError('own failure')
        self.assertEqual(colours.snapshot(self.obj), current)

    def test_old_scene_records_keep_existing_guards(self):
        del self.record['colours']
        self.edit([1, 0, 0, 1])
        self.assertEqual(colours.changes(self.obj, self.record, self.document), {})

    def test_float_writer_preserves_stride_padding_and_other_rows(self):
        binary = bytearray(range(88))
        before = bytes(binary)
        edits = {'accessor': 1, 'values': {2: [.25, .5, .75, .125]}}
        colours.write(self.document, binary, edits)
        self.assertEqual(binary[:56], before[:56])
        self.assertEqual(binary[72:], before[72:])
        self.assertEqual(struct.unpack_from('<4f', binary, 56), (.25, .5, .75, .125))

    def test_normalized_writer_rounds_alpha_without_srgb_conversion(self):
        self.document['accessors'][1].update(componentType=5123, normalized=True)
        binary = bytearray(88)
        colours.write(self.document, binary, {'accessor': 1, 'values': {2: [.25, .5, .75, .125]}})
        self.assertEqual(struct.unpack_from('<4H', binary, 56), (16384, 32768, 49151, 8192))


if __name__ == '__main__':
    unittest.main(argv=[sys.argv[0]])
