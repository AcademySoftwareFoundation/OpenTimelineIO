#!/usr/bin/env python
#
# SPDX-License-Identifier: Apache-2.0
# Copyright Contributors to the OpenTimelineIO project

"""Tests for the OTIOZ adapter."""

import unittest
import os
import stat
import sys
import zipfile
import pathlib
import tempfile
from unittest import mock

import opentimelineio as otio
import opentimelineio.test_utils as otio_test_utils


class OTIOZTester(unittest.TestCase, otio_test_utils.OTIOAssertions):
    def test_round_trip(self):
        with tempfile.TemporaryDirectory() as temp_dir:

            # Create a timeline
            tl = otio.schema.Timeline()
            tr = otio.schema.Track()
            tl.tracks.append(tr)
            cl = otio.schema.Clip()
            tr.append(cl)

            # Add a media reference
            ref = otio.schema.ExternalReference("video.mov")
            cl.media_reference = ref
            pathlib.Path(os.path.join(temp_dir, ref.target_url)).touch()

            # Write to otioz
            otioz_path = os.path.join(temp_dir, "round_trip.otioz")
            otio.adapters.write_to_file(
                tl,
                otioz_path,
                relative_media_base_dir=temp_dir)

            # Read from otiod
            result = otio.adapters.read_from_file(otioz_path)
            self.assertIsNotNone(result)

    def test_target_schema_versions(self):
        """A bundle can be written at older schema versions, for an older OTIO
        to read."""
        with tempfile.TemporaryDirectory() as temp_dir:
            tl = otio.schema.Timeline()
            tl.tracks.markers.append(
                otio.schema.Marker(name="m", color=otio.core.Color.GREEN))

            otioz_path = os.path.join(temp_dir, "versions.otioz")
            otio.adapters.write_to_file(
                tl, otioz_path, target_schema_versions={"Marker": 2})

            with zipfile.ZipFile(otioz_path) as zf:
                content = zf.read("content.otio").decode("utf-8")
            self.assertIn('"Marker.2"', content)

            result = otio.adapters.read_from_file(otioz_path)
            self.assertEqual(result.tracks.markers[0].color,
                             otio.core.Color.GREEN)

    def test_target_schema_versions_from_env(self):
        """OTIO_DEFAULT_TARGET_VERSION_FAMILY_LABEL is used when
        target_schema_versions isn't given, as for .otio files."""
        with tempfile.TemporaryDirectory() as temp_dir, mock.patch.dict(
            os.environ,
            {"OTIO_DEFAULT_TARGET_VERSION_FAMILY_LABEL": "OTIO_CORE:0.18.1"}
        ):
            tl = otio.schema.Timeline()
            tl.tracks.markers.append(
                otio.schema.Marker(name="m", color=otio.core.Color.GREEN))

            otioz_path = os.path.join(temp_dir, "env.otioz")
            otio.adapters.write_to_file(tl, otioz_path)

            with zipfile.ZipFile(otioz_path) as zf:
                content = zf.read("content.otio").decode("utf-8")
            self.assertIn('"Marker.2"', content)

    def test_dry_run(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            tl = otio.schema.Timeline()
            tr = otio.schema.Track()
            tl.tracks.append(tr)
            cl = otio.schema.Clip()
            tr.append(cl)
            cl.media_reference = otio.schema.ExternalReference("video.mov")
            with open(os.path.join(temp_dir, "video.mov"), "wb") as f:
                f.write(b"\0" * 1000)

            # The size includes the media, and nothing is written
            otioz_path = os.path.join(temp_dir, "dry_run.otioz")
            size = otio.adapters.write_to_file(
                tl,
                otioz_path,
                relative_media_base_dir=temp_dir,
                dryrun=True)
            self.assertGreater(size, 1000)
            self.assertFalse(os.path.exists(otioz_path))

    @unittest.skipIf(sys.platform == "win32", "no Unix permissions")
    def test_text_entry_permissions(self):
        """content.otio and version.txt are written from memory, and must
        still extract as readable files."""
        with tempfile.TemporaryDirectory() as temp_dir:
            otioz_path = os.path.join(temp_dir, "perms.otioz")
            otio.adapters.write_to_file(otio.schema.Timeline(), otioz_path)

            with zipfile.ZipFile(otioz_path) as z:
                for name in ("content.otio", "version.txt"):
                    mode = z.getinfo(name).external_attr >> 16
                    self.assertTrue(stat.S_ISREG(mode), name)
                    self.assertTrue(mode & stat.S_IRUSR, name)

            extract_path = os.path.join(temp_dir, "extracted")
            otio.adapters.read_from_file(
                otioz_path, extract_to_directory=extract_path)
            content = os.path.join(extract_path, "content.otio")
            self.assertTrue(os.stat(content).st_mode & stat.S_IRUSR)
            with open(content) as f:
                self.assertIn("Timeline", f.read())

    @unittest.skipIf(sys.platform == "win32", "no Unix permissions")
    def test_extract_old_bundle_without_permissions(self):
        """Bundles written by older OTIO have no permissions on their text
        entries; they must still extract as readable files."""
        with tempfile.TemporaryDirectory() as temp_dir:
            otioz_path = os.path.join(temp_dir, "old.otioz")
            content = otio.adapters.write_to_string(
                otio.schema.Timeline(), "otio_json")
            with zipfile.ZipFile(otioz_path, "w") as z:
                for name, data in (("version.txt", "1.0.0"),
                                   ("content.otio", content)):
                    info = zipfile.ZipInfo(name)
                    info.create_system = 3      # Unix, mode 0
                    info.external_attr = 0
                    z.writestr(info, data)

            extract_path = os.path.join(temp_dir, "extracted")
            otio.adapters.read_from_file(
                otioz_path, extract_to_directory=extract_path)
            for name in ("content.otio", "version.txt"):
                mode = os.stat(os.path.join(extract_path, name)).st_mode
                self.assertTrue(mode & stat.S_IRUSR, name)

    @unittest.skipIf(sys.platform == "win32", "no Unix permissions")
    def test_extract_keeps_read_only_entries(self):
        """Entries the owner can read keep the permissions the zip
        recorded, so read-only ones are not made writable."""
        with tempfile.TemporaryDirectory() as temp_dir:
            otioz_path = os.path.join(temp_dir, "read_only.otioz")
            content = otio.adapters.write_to_string(
                otio.schema.Timeline(), "otio_json")
            with zipfile.ZipFile(otioz_path, "w") as z:
                for name, data in (("version.txt", "1.0.0"),
                                   ("content.otio", content)):
                    info = zipfile.ZipInfo(name)
                    info.create_system = 3      # Unix, r--r--r--
                    info.external_attr = (stat.S_IFREG | 0o444) << 16
                    z.writestr(info, data)

            extract_path = os.path.join(temp_dir, "extracted")
            otio.adapters.read_from_file(
                otioz_path, extract_to_directory=extract_path)
            for name in ("content.otio", "version.txt"):
                mode = os.stat(os.path.join(extract_path, name)).st_mode
                self.assertEqual(stat.S_IMODE(mode), 0o444, name)


if __name__ == "__main__":
    unittest.main()
