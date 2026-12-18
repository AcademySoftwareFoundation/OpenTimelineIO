// SPDX-License-Identifier: Apache-2.0
// Copyright Contributors to the OpenTimelineIO project

#include "otio_bindings.h"
#include "opentimelineio/deserialization.h"
#include "opentimelineio/serializableObject.h"
#include "opentimelineio/serialization.h"
#include "opentimelineio/stackAlgorithm.h"
#include "opentimelineio/typeRegistry.h"
#include "otio_anyDictionary.h"
#include "otio_anyVector.h"
#include "otio_errorStatusHandler.h"
#include "otio_utils.h"
#include <pybind11/functional.h>
#include <pybind11/pybind11.h>

#include <Imath/ImathBox.h>

namespace py = pybind11;
using namespace pybind11::literals;

// temporarily disabling this feature while I chew on it
const static bool EXCEPTION_ON_DOUBLE_REGISTER = false;

static void
register_python_type(
    py::object  class_object,
    std::string schema_name,
    int         schema_version)
{
    std::function<SerializableObject*()> create = [class_object]() {
        py::gil_scoped_acquire acquire;

        py::object                     python_so = class_object();
        SerializableObject::Retainer<> r(
            py::cast<SerializableObject*>(python_so));

        // we need to dispose of the reference to python_so now,
        // while r exists to keep the object we just created alive.
        // (If we let python_so be destroyed when we leave the function,
        // then the C++ object we just created would be immediately
        // destroyed then.)

        python_so = py::object();
        return r.take_value();
    };

    // @TODO: further discussion required about preventing double registering
#if 0
    if (
            !TypeRegistry::instance().register_type(
                schema_name,
                schema_version,
                nullptr,
                create,
                schema_name
            )
            && EXCEPTION_ON_DOUBLE_REGISTER
    ) {
        auto err = ErrorStatusHandler();
        err.error_status = ErrorStatus(
                ErrorStatus::INTERNAL_ERROR,
                "Schema: " + schema_name + " has already been registered."
        );
    }
#else
    TypeRegistry::instance().register_type(
        schema_name,
        schema_version,
        nullptr,
        create,
        schema_name);
#endif
}

static bool
register_upgrade_function(
    std::string const&                              schema_name,
    int                                             version_to_upgrade_to,
    std::function<void(AnyDictionaryProxy*)> const& upgrade_function_obj)
{
    std::function<void(AnyDictionary * d)> upgrade_function =
        [upgrade_function_obj](AnyDictionary* d) {
            py::gil_scoped_acquire acquire;

            auto ptr = d->get_or_create_mutation_stamp();
            upgrade_function_obj((AnyDictionaryProxy*) ptr);
        };

    // further discussion required about preventing double registering
#if 0
    if (
            !TypeRegistry::instance().register_upgrade_function(
                schema_name,
                version_to_upgrade_to,
                upgrade_function
            ) //&& EXCEPTION_ON_DOUBLE_REGISTER
    )
    {
        auto err = ErrorStatusHandler();
        err.error_status = ErrorStatus(
                ErrorStatus::INTERNAL_ERROR,
                "Upgrade function already exists for " + schema_name
        );
        return false;
    }

    return true;
#else
    return TypeRegistry::instance().register_upgrade_function(
        schema_name,
        version_to_upgrade_to,
        upgrade_function);
#endif
}

static bool
register_downgrade_function(
    std::string const&                              schema_name,
    int                                             version_to_downgrade_from,
    std::function<void(AnyDictionaryProxy*)> const& downgrade_function_obj)
{
    std::function<void(AnyDictionary * d)> downgrade_function =
        ([downgrade_function_obj](AnyDictionary* d) {
            py::gil_scoped_acquire acquire;

            auto ptr = d->get_or_create_mutation_stamp();
            downgrade_function_obj((AnyDictionaryProxy*) ptr);
        });

    // further discussion required about preventing double registering
#if 0
    if (
            !TypeRegistry::instance().register_downgrade_function(
                schema_name,
                version_to_downgrade_from,
                downgrade_function
            ) //&& EXCEPTION_ON_DOUBLE_REGISTER
    )
    {
        auto err = ErrorStatusHandler();
        err.error_status = ErrorStatus(
                ErrorStatus::INTERNAL_ERROR,
                "Downgrade function already exists for " + schema_name
        );
        return false;
    }
    return true;
#else
    return TypeRegistry::instance().register_downgrade_function(
        schema_name,
        version_to_downgrade_from,
        downgrade_function);
#endif
}

static void
set_type_record(SerializableObject* so, std::string schema_name)
{
    TypeRegistry::instance().set_type_record(
        so,
        schema_name,
        ErrorStatusHandler());
}

static SerializableObject*
instance_from_schema(
    std::string schema_name,
    int         schema_version,
    py::object  data)
{
    AnyDictionary object_data = py_to_any_dictionary(data);
    auto          result      = TypeRegistry::instance().instance_from_schema(
        schema_name,
        schema_version,
        object_data,
        ErrorStatusHandler());
    return result;
}

PYBIND11_MODULE(_otio, m)
{
    // Import _opentime before actually creating the bindings
    // for _otio. This allows the import of _otio without
    // manually importing _opentime before. For example: python -c 'import opentimelineio._otio'
    py::module_::import("opentimelineio._opentime");

    m.doc() = "Bindings to C++ OTIO implementation";

    otio_exception_bindings(m);
    otio_any_dictionary_bindings(m);
    otio_any_vector_bindings(m);
    otio_imath_bindings(m);
    otio_serializable_object_bindings(m);
    otio_tests_bindings(m);
    otio_bundle_bindings(m);
    otio_edit_algorithm_bindings(m);

    m.def(
         "_serialize_json_to_string",
         [](PyAny*                    pyAny,
            const schema_version_map& schema_version_targets,
            int                       indent) {
             auto result = serialize_json_to_string(
                 pyAny->a,
                 &schema_version_targets,
                 ErrorStatusHandler(),
                 indent);

             return result;
         },
         "value"_a,
         "schema_version_targets"_a,
         "indent"_a)
        .def(
            "_serialize_json_to_file",
            [](PyAny*                    pyAny,
               std::string               filename,
               const schema_version_map& schema_version_targets,
               int                       indent) {
                return serialize_json_to_file(
                    pyAny->a,
                    filename,
                    &schema_version_targets,
                    ErrorStatusHandler(),
                    indent);
            },
            "value"_a,
            "filename"_a,
            "schema_version_targets"_a,
            "indent"_a)
        .def(
            "deserialize_json_from_string",
            [](std::string input) {
                std::any result;
                deserialize_json_from_string(
                    input,
                    &result,
                    ErrorStatusHandler());
                return any_to_py(result, true /*top_level*/);
            },
            "input"_a,
            R"docstring(Read an OTIO JSON string and return the object it contains.

The ``OTIO_SCHEMA`` key sets the class of the returned object, which is usually a :class:`.Timeline` or a :class:`.SerializableCollection`.  Data written with an older schema version is upgraded as it is read.  If the schema name is not registered, an ``UnknownSchema`` is returned.

Invalid JSON raises a ``ValueError``.  A schema version newer than the registered one raises an ``UnsupportedSchemaError``.

Sample Code:

.. code-block:: python

    import opentimelineio as otio

    text = otio.core.serialize_json_to_string(otio.schema.Clip(name="shot_010"))

    clip = otio.core.deserialize_json_from_string(text)
    print(type(clip).__name__, clip.name)       # Clip shot_010

:param str input: The JSON text to read.

:returns: The root object in the string.
:rtype: SerializableObject
)docstring")
        .def(
            "deserialize_json_from_file",
            [](std::string filename) {
                std::any result;
                deserialize_json_from_file(
                    filename,
                    &result,
                    ErrorStatusHandler());
                return any_to_py(result, true /*top_level*/);
            },
            "filename"_a,
            R"docstring(Read an OTIO JSON file and return the object it contains.

This works like :func:`~opentimelineio.core.deserialize_json_from_string`, but reads from a file.  A file that cannot be opened raises an ``OSError``, such as ``FileNotFoundError``.  To read other file formats, use :func:`opentimelineio.adapters.read_from_file` instead.

Sample Code:

.. code-block:: python

    import opentimelineio as otio

    timeline = otio.schema.Timeline(name="my_edit")
    otio.core.serialize_json_to_file(timeline, "my_edit.otio")

    restored = otio.core.deserialize_json_from_file("my_edit.otio")
    print(restored.name)                        # my_edit

:param str filename: Path of the file to read.

:returns: The root object in the file.
:rtype: SerializableObject
)docstring");

    py::class_<PyAny>(m, "PyAny")
        // explicitly map python bool, int and double classes so that they
        // do NOT accidentally cast in valid values
        .def(py::init([](py::bool_ b) {
            bool result = b.cast<bool>();
            return new PyAny(result);
        }))
        .def(py::init([](py::int_ i) {
            int64_t result = i.cast<int64_t>();
            return new PyAny(result);
        }))
        .def(py::init([](py::float_ d) {
            double result = d.cast<double>();
            return new PyAny(result);
        }))
        .def(py::init([](std::string s) { return new PyAny(s); }))
        .def(py::init([](py::none) { return new PyAny(); }))
        .def(py::init([](SerializableObject* s) { return new PyAny(s); }))
        .def(py::init([](RationalTime rt) { return new PyAny(rt); }))
        .def(py::init([](TimeRange tr) { return new PyAny(tr); }))
        .def(py::init([](TimeTransform tt) { return new PyAny(tt); }))
        .def(py::init([](Color c) { return new PyAny(c); }))
        .def(py::init([](IMATH_NAMESPACE::V2d v2d) { return new PyAny(v2d); }))
        .def(py::init([](IMATH_NAMESPACE::Box2d box2d) {
            return new PyAny(box2d);
        }))
        .def(py::init([](AnyVectorProxy* p) {
            return new PyAny(p->fetch_any_vector());
        }))
        .def(py::init([](AnyDictionaryProxy* p) {
            return new PyAny(p->fetch_any_dictionary());
        }));

    m.def(
        "register_serializable_object_type",
        &register_python_type,
        "class_object"_a,
        "schema_name"_a,
        "schema_version"_a);
    m.def(
        "set_type_record",
        &set_type_record,
        "serializable_obejct"_a,
        "schema_name"_a,
        R"docstring(Set which registered schema an object belongs to.

The schema decides the name and version that are written to the object's ``OTIO_SCHEMA`` key.  It does not change the object's Python class or its fields.

This is not usually called directly.  Classes registered with :func:`~opentimelineio.core.register_type` call it whenever an instance is created.

Raises a ``ValueError`` if ``schema_name`` is not registered.

Sample Code:

.. code-block:: python

    import opentimelineio as otio

    @otio.core.register_type
    class Shot(otio.core.SerializableObject):
        _serializable_label = "Shot.1"

    so = otio.core.SerializableObject()
    print(so.schema_name())                     # SerializableObject

    otio.core.set_type_record(so, "Shot")
    print(so.schema_name())                     # Shot

:param SerializableObject serializable_obejct: The object to change.
:param str schema_name: Name of a registered schema, without the version.
)docstring");
    m.def(
        "install_external_keepalive_monitor",
        &install_external_keepalive_monitor,
        "so"_a,
        "apply_now"_a,
        R"docstring(Keep an object's Python instance alive for as long as C++ is using the object.

OTIO objects are C++ objects with a Python instance wrapped around them.  Anything stored only on the Python instance, such as an attribute that is not part of the schema, would be lost if Python discarded the instance while a parent :class:`~Composition` still held the C++ object.  The monitor prevents that, and lets go once C++ no longer needs the object.

This is not usually called directly.  OTIO installs the monitor for you, and applies it whenever an attribute is set on an object.  Calling it more than once on the same object is harmless.

Sample Code:

.. code-block:: python

    import opentimelineio as otio

    track = otio.schema.Track(children=[otio.schema.Clip(name="shot_010")])

    # Setting an attribute applies the monitor, so the clip's Python instance
    # is kept, even though no Python variable refers to it
    track[0].my_note = "check the color"
    print(track[0].my_note)                     # check the color

:param SerializableObject so: The object to monitor.
:param bool apply_now: If ``True``, check straight away whether the Python instance needs to be kept.  If ``False``, wait until C++ starts or stops sharing the object.
)docstring");
    m.def(
        "instance_from_schema",
        &instance_from_schema,
        "schema_name"_a,
        "schema_version"_a,
        "data"_a,
        R"docstring(Create an object from a schema name, a schema version and a dictionary of its fields.

This is useful for creating objects from a schemadef plugin without importing its Python module.  If ``schema_version`` is older than the registered version, the upgrade functions are run on a copy of ``data`` first.  If the schema name is not registered, an ``UnknownSchema`` is returned.

``data`` uses the field names found in the JSON, which can differ from the arguments of the class.  They must match the layout of ``schema_version``.

Sample Code:

.. code-block:: python

    import opentimelineio as otio

    rt = otio.opentime.RationalTime
    tr = otio.opentime.TimeRange

    marker = otio.core.instance_from_schema(
        "Marker", 2, {"name": "fix_me", "marked_range": tr(rt(10, 24), rt(1, 24))}
    )
    print(type(marker).__name__, marker.name)   # Marker fix_me

    # Version 1 of Marker stored its range in a field called "range"
    old = otio.core.instance_from_schema(
        "Marker", 1, {"name": "old", "range": tr(rt(10, 24), rt(1, 24))}
    )
    print(old.marked_range == marker.marked_range)  # True

:param str schema_name: Name of the schema, for example ``"Marker"``.
:param int schema_version: Version of the schema that ``data`` was written for.
:param dict data: The object's fields.

:returns: The new object.
:rtype: SerializableObject
:raises UnsupportedSchemaError: when the requested schema version is greater than the registered schema version.
)docstring");
    m.def(
        "type_version_map",
        []() {
            schema_version_map tmp;
            TypeRegistry::instance().type_version_map(tmp);
            return tmp;
        },
        R"docstring(Return the name and current version of every registered schema.

This includes OTIO's own schemas, and any added with :func:`~opentimelineio.core.register_type`.  For the versions used by earlier OTIO releases, see :func:`~opentimelineio.core.release_to_schema_version_map`.

Sample Code:

.. code-block:: python

    import opentimelineio as otio

    versions = otio.core.type_version_map()
    print(versions["Clip"])                     # 2

    # Check whether a schema is available
    print("MyStudioShot" in versions)           # False

:returns: Dictionary mapping each schema name to its current version.
:rtype: dict[str, int]
)docstring");
    m.def(
        "register_upgrade_function",
        &register_upgrade_function,
        "schema_name"_a,
        "version_to_upgrade_to"_a,
        "upgrade_function"_a);
    m.def(
        "register_downgrade_function",
        &register_downgrade_function,
        "schema_name"_a,
        "version_to_downgrade_from"_a,
        "downgrade_function"_a);
    m.def(
        "release_to_schema_version_map",
        []() { return label_to_schema_version_map(CORE_VERSION_MAP); },
        R"docstring(Return the schema versions used by each OTIO release.

The result is keyed by release, for example ``{"0.15.0": {"Clip": 2, ...}}``.  Pass the entry for one release as the ``schema_version_targets`` of :func:`~opentimelineio.core.serialize_json_to_string` or :func:`~opentimelineio.core.serialize_json_to_file` to write JSON that the older release can read.

The map is the ``CORE_VERSION_MAP`` that is compiled into OTIO.  It only covers OTIO's own schemas, not those added by plugins.  To use version sets from a plugin manifest as well, see :func:`opentimelineio.versioning.fetch_map`.

Sample Code:

.. code-block:: python

    import opentimelineio as otio

    releases = otio.core.release_to_schema_version_map()
    print(releases["0.14.0"]["Clip"])           # 1
    print(releases["0.15.0"]["Clip"])           # 2

    # Write a clip that OTIO 0.14.0 can read
    clip = otio.schema.Clip(name="shot_010")
    text = otio.core.serialize_json_to_string(clip, releases["0.14.0"])
    print('"OTIO_SCHEMA": "Clip.1"' in text)    # True

:returns: Dictionary mapping each release to a dictionary of schema names and versions.
:rtype: dict[str, dict[str, int]]
)docstring");
    m.def(
        "flatten_stack",
        [](Stack* s) { return flatten_stack(s, ErrorStatusHandler()); },
        "in_stack"_a,
        R"docstring(Flatten the tracks of a :class:`.Stack` into a single new :class:`.Track`.

The result holds what is seen when looking down from the top of the stack.  The last track is the top one.  Wherever it has a :class:`.Gap` or a disabled item, the track beneath shows through.  Disabled tracks are skipped.

The new track is named ``"Flattened"`` and holds copies, so the original stack is not changed.  Items that are partly covered are trimmed, and can be split into several pieces.  Nested compositions are copied as they are, not flattened.  The :attr:`~Item.source_range` of the stack and of its tracks is ignored.

Every child of the stack must be a :class:`.Track`.  Anything else raises a ``ValueError``.

Also available as ``otio.algorithms.flatten_stack``.

Sample Code:

.. code-block:: python

    import opentimelineio as otio

    rt = otio.opentime.RationalTime
    tr = otio.opentime.TimeRange

    # A 72 frame shot, with a 24 frame title over the middle of it
    shot = otio.schema.Clip(name="shot_010", source_range=tr(rt(0, 24), rt(72, 24)))
    title = otio.schema.Clip(name="title", source_range=tr(rt(0, 24), rt(24, 24)))

    v1 = otio.schema.Track(name="V1", children=[shot])
    v2 = otio.schema.Track(name="V2", children=[otio.schema.Gap(duration=rt(24, 24)), title])
    stack = otio.schema.Stack(children=[v1, v2])

    # The title splits the shot in two
    flat = otio.core.flatten_stack(stack)
    print([clip.name for clip in flat])         # ['shot_010', 'title', 'shot_010']

    # Flatten a list of tracks instead of a stack
    flat = otio.core.flatten_stack([v1, v2])
    print(len(flat))                            # 3

:param Stack in_stack: The stack to flatten.

:returns: The flattened track.
:rtype: Track
)docstring");
    m.def(
        "flatten_stack",
        [](std::vector<Track*> tracks) {
            return flatten_stack(tracks, ErrorStatusHandler());
        },
        "tracks"_a,
        R"docstring(Flatten a list of tracks into a single new :class:`.Track`.

This works like flattening a :class:`.Stack`, with the last track in the list on top.  Unlike a stack, disabled tracks in the list are not skipped.

:param list[Track] tracks: The tracks to flatten, from bottom to top.

:returns: The flattened track.
:rtype: Track
)docstring");

    void _build_any_to_py_dispatch_table();
    _build_any_to_py_dispatch_table();
}
