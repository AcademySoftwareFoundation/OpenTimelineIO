// SPDX-License-Identifier: Apache-2.0
// Copyright Contributors to the OpenTimelineIO project

#include "otio_errorStatusHandler.h"
#include <pybind11/operators.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include "opentimelineio/clip.h"
#include "opentimelineio/color.h"
#include "opentimelineio/composable.h"
#include "opentimelineio/composition.h"
#include "opentimelineio/effect.h"
#include "opentimelineio/externalReference.h"
#include "opentimelineio/freezeFrame.h"
#include "opentimelineio/gap.h"
#include "opentimelineio/generatorReference.h"
#include "opentimelineio/imageSequenceReference.h"
#include "opentimelineio/item.h"
#include "opentimelineio/linearTimeWarp.h"
#include "opentimelineio/marker.h"
#include "opentimelineio/mediaReference.h"
#include "opentimelineio/missingReference.h"
#include "opentimelineio/serializableCollection.h"
#include "opentimelineio/stack.h"
#include "opentimelineio/timeEffect.h"
#include "opentimelineio/timeline.h"
#include "opentimelineio/track.h"
#include "opentimelineio/transition.h"
#include "opentimelineio/unknownSchema.h"

#include "otio_anyDictionary.h"
#include "otio_utils.h"

#include "Imath/ImathBox.h"

namespace py = pybind11;
using namespace pybind11::literals;

using MarkerVectorProxy = MutableSequencePyAPI<
    std::vector<SerializableObject::Retainer<Marker>>,
    Marker*>;

using EffectVectorProxy = MutableSequencePyAPI<
    std::vector<SerializableObject::Retainer<Effect>>,
    Effect*>;

using TrackVectorProxy = MutableSequencePyAPI<
    std::vector<SerializableObject::Retainer<Track>>,
    Track*>;

using SOWithMetadata = SerializableObjectWithMetadata;

namespace {

template <typename T>
std::vector<T*>
vector_or_default(std::optional<std::vector<T*>> item)
{
    if (item.has_value())
    {
        return item.value();
    }

    return std::vector<T*>();
}

template <typename T, typename U>
bool
find_children(
    T*                                t,
    py::object                        descended_from_type,
    std::optional<TimeRange> const&   search_range,
    bool                              shallow_search,
    std::vector<SerializableObject*>& l)
{
    if (descended_from_type.is(py::type::handle_of<U>()))
    {
        for (const auto& child: t->template find_children<U>(
                 ErrorStatusHandler(),
                 search_range,
                 shallow_search))
        {
            l.push_back(child.value);
        }
        return true;
    }
    return false;
}

template <typename T>
std::vector<SerializableObject*>
find_children(
    T*                              t,
    py::object                      descended_from_type,
    std::optional<TimeRange> const& search_range,
    bool                            shallow_search = false)
{
    std::vector<SerializableObject*> l;
    if (find_children<T, Clip>(
            t,
            descended_from_type,
            search_range,
            shallow_search,
            l))
        ;
    else if (find_children<T, Composition>(
                 t,
                 descended_from_type,
                 search_range,
                 shallow_search,
                 l))
        ;
    else if (find_children<T, Gap>(
                 t,
                 descended_from_type,
                 search_range,
                 shallow_search,
                 l))
        ;
    else if (find_children<T, Item>(
                 t,
                 descended_from_type,
                 search_range,
                 shallow_search,
                 l))
        ;
    else if (find_children<T, Stack>(
                 t,
                 descended_from_type,
                 search_range,
                 shallow_search,
                 l))
        ;
    else if (find_children<T, Timeline>(
                 t,
                 descended_from_type,
                 search_range,
                 shallow_search,
                 l))
        ;
    else if (find_children<T, Track>(
                 t,
                 descended_from_type,
                 search_range,
                 shallow_search,
                 l))
        ;
    else if (find_children<T, Transition>(
                 t,
                 descended_from_type,
                 search_range,
                 shallow_search,
                 l))
        ;
    else
    {
        for (const auto& child: t->template find_children<Composable>(
                 ErrorStatusHandler(),
                 search_range,
                 shallow_search))
        {
            l.push_back(child.value);
        }
    }
    return l;
}

template <typename T>
std::vector<SerializableObject*>
find_clips(
    T*                              t,
    std::optional<TimeRange> const& search_range,
    bool                            shallow_search = false)
{
    std::vector<SerializableObject*> l;
    for (const auto& clip:
         t->find_clips(ErrorStatusHandler(), search_range, shallow_search))
    {
        l.push_back(clip.value);
    }
    return l;
}
} // namespace

/*
template <typename T> static std::string repr(T const& value) {
    return pybind11::cast<std::string>(pybind11::repr(pybind11::cast(value)));
}

template <typename T> static std::string repr(std::optional<T> const& value) {
    return value ? repr(*value) : "None";
}

static std::string repr(AnyDictionary& value) {
    auto proxy = (AnyDictionaryProxy*) value.get_or_create_mutation_stamp();
    return repr(proxy);
}

template <typename T> static std::string str(T const& value) {
    return pybind11::cast<std::string>(pybind11::str(pybind11::cast(value)));
}

template <typename T> static std::string str(std::optional<T> const& value) {
    return value ? str(*value) : "None";
}

static std::string str(AnyDictionary& value) {
    auto proxy = (AnyDictionaryProxy*) value.get_or_create_mutation_stamp();
    return str(proxy);
}
*/

template <typename CONTAINER, typename ITEM>
class ContainerIterator
{
public:
    ContainerIterator(CONTAINER* container)
        : _container(container)
        , _it(0)
    {}

    ContainerIterator* iter() { return this; }

    ITEM next()
    {
        if (_it == _container->children().size())
        {
            throw pybind11::stop_iteration();
        }

        return _container->children()[_it++];
    }

private:
    CONTAINER* _container;
    size_t     _it;
};

static void
define_bases1(py::module m)
{
    py::class_<SerializableObject, managing_ptr<SerializableObject>>(
        m,
        "SerializableObject",
        py::dynamic_attr(),
        R"docstring(
:class:`SerializableObject` is the root base class for every OTIO object that can be written to and read from JSON.  It is not usually created directly.

Timeline objects such as :class:`.Timeline`, :class:`.Clip` and :class:`.Marker` do not derive from it directly.  They derive from :class:`SerializableObjectWithMetadata`, which adds a name and a metadata dictionary.  The plugin classes, such as ``PythonPlugin``, and ``UnknownSchema`` derive from :class:`SerializableObject` directly.

Each serialized object records its schema name and version in the ``OTIO_SCHEMA`` key, for example ``"Clip.2"``.  When reading, that key decides which class is created.  If the schema name is not registered, the data is kept as an ``UnknownSchema`` so that it is written back out unchanged.

To add your own schema, subclass :class:`SerializableObject` and register it with :func:`~opentimelineio.core.register_type`.

Sample Code:

.. code-block:: python

    import opentimelineio as otio

    clip = otio.schema.Clip(name="shot_010")
    print(clip.schema_name(), clip.schema_version())    # Clip 2

    # Write to JSON and read it back
    text = clip.to_json_string()
    restored = otio.core.SerializableObject.from_json_string(text)
    print(type(restored).__name__)                      # Clip

    # Compare by value, not identity
    print(restored == clip)                             # False
    print(restored.is_equivalent_to(clip))              # True

    # Make an independent copy
    other = clip.clone()
    other.name = "shot_020"
    print(clip.name)                                    # shot_010
    print(other.name)                                   # shot_020
)docstring")
        .def(py::init<>())
        .def_property_readonly(
            "_dynamic_fields",
            [](SerializableObject* s) {
                auto ptr = s->dynamic_fields().get_or_create_mutation_stamp();
                return (AnyDictionaryProxy*) (ptr);
            },
            py::return_value_policy::take_ownership)
        .def(
            "is_equivalent_to",
            &SerializableObject::is_equivalent_to,
            "other"_a.none(false),
            R"docstring(Return ``True`` if ``other`` has the same schema and the same serialized contents as this object.

Child objects are compared by value too.  Unlike ``==``, two separate objects can be equivalent.)docstring")
        .def(
            "clone",
            [](SerializableObject* so) {
                return so->clone(ErrorStatusHandler());
            },
            R"docstring(Return a deep copy of this object.

Child objects are copied as well, so changing the copy does not change the original.  ``copy.deepcopy()`` does the same thing.)docstring")
        .def(
            "to_json_string",
            [](SerializableObject* so, int indent) {
                return so->to_json_string(ErrorStatusHandler(), {}, indent);
            },
            "indent"_a = 4,
            R"docstring(Return this object, and everything it contains, as an OTIO JSON string.

:param indent: Number of spaces to indent each level.  A negative value writes everything on one line.)docstring")
        .def(
            "to_json_file",
            [](SerializableObject* so, std::string file_name, int indent) {
                return so
                    ->to_json_file(file_name, ErrorStatusHandler(), {}, indent);
            },
            "file_name"_a,
            "indent"_a = 4,
            R"docstring(Write this object, and everything it contains, to a file as OTIO JSON.

To write other file formats, use :func:`opentimelineio.adapters.write_to_file` instead.

:param file_name: Path of the file to write.
:param indent: Number of spaces to indent each level.  A negative value writes everything on one line.)docstring")
        .def_static(
            "from_json_file",
            [](std::string file_name) {
                return SerializableObject::from_json_file(
                    file_name,
                    ErrorStatusHandler());
            },
            "file_name"_a,
            R"docstring(Read an OTIO JSON file and return the object it contains.

The class of the returned object is set by the file's ``OTIO_SCHEMA`` key, for example a :class:`.Timeline`.  To read other file formats, use :func:`opentimelineio.adapters.read_from_file` instead.

:param file_name: Path of the file to read.)docstring")
        .def_static(
            "from_json_string",
            [](std::string input) {
                return SerializableObject::from_json_string(
                    input,
                    ErrorStatusHandler());
            },
            "input"_a,
            R"docstring(Read an OTIO JSON string and return the object it contains.

The class of the returned object is set by the string's ``OTIO_SCHEMA`` key.  Invalid JSON raises a ``ValueError``.

:param input: The JSON text to read.)docstring")
        .def(
            "schema_name",
            &SerializableObject::schema_name,
            "Return the name of this object's schema, for example ``\"Clip\"``.")
        .def(
            "schema_version",
            &SerializableObject::schema_version,
            "Return the version of this object's schema, for example ``2`` for ``Clip.2``.")
        .def_property_readonly(
            "is_unknown_schema",
            &SerializableObject::is_unknown_schema,
            R"docstring(``True`` if this object was read from a schema that is not registered, so it was loaded as an ``UnknownSchema``.)docstring");

    py::class_<UnknownSchema, SerializableObject, managing_ptr<UnknownSchema>>(
        m,
        "UnknownSchema")
        .def_property_readonly("data", [](UnknownSchema* schema) {
                AnyDictionary copy = schema->data();
                return any_to_py(copy, true /*top_level*/);
            })
        .def_property_readonly(
            "original_schema_name",
            &UnknownSchema::original_schema_name)
        .def_property_readonly(
            "original_schema_version",
            &UnknownSchema::original_schema_version);

    py::class_<
        SOWithMetadata,
        SerializableObject,
        managing_ptr<SOWithMetadata>>(
        m,
        "SerializableObjectWithMetadata",
        py::dynamic_attr(),
        R"docstring(
:class:`SerializableObjectWithMetadata` is a :class:`SerializableObject` with a :attr:`name` and a :attr:`metadata` dictionary.  It is not usually created directly.

Every timeline object in :mod:`opentimelineio.schema` is a :class:`SerializableObjectWithMetadata`.  :class:`.Timeline`, :class:`.SerializableCollection`, :class:`.Marker`, :class:`.Effect`, :class:`~MediaReference` and :class:`~Composable` derive from it directly.  The rest, such as :class:`.Track` and :class:`.Clip`, derive from one of those.

:attr:`metadata` holds any extra information that OTIO itself does not model, such as IDs from a production tracking system.  It is written to and read from JSON along with the rest of the object.  To avoid clashes between tools, store each tool's data under its own top-level key.

Sample Code:

.. code-block:: python

    import opentimelineio as otio

    clip = otio.schema.Clip(
        name="shot_010",
        metadata={"my_studio": {"shot_id": "ABC_010"}},
    )

    # Metadata behaves like a dictionary, and can be changed in place
    clip.metadata["my_studio"]["status"] = "final"
    print(clip.metadata["my_studio"]["status"])     # final

    # Metadata is kept when writing and reading JSON
    restored = otio.core.SerializableObject.from_json_string(clip.to_json_string())
    print(restored.metadata["my_studio"]["shot_id"])    # ABC_010
)docstring")
        .def(
            py::init([](std::string name, py::object metadata) {
                return new SOWithMetadata(name, py_to_any_dictionary(metadata));
            }),
            py::arg_v("name"_a = std::string()),
            py::arg_v("metadata"_a = py::none()))
        .def_property_readonly(
            "metadata",
            [](SOWithMetadata* s) {
                auto ptr = s->metadata().get_or_create_mutation_stamp();
                return (AnyDictionaryProxy*) (ptr);
            },
            py::return_value_policy::take_ownership,
            R"docstring(Dictionary of extra information about this object, such as IDs from other tools.  Keys must be strings.  Values can be ``None``, ``bool``, ``int``, ``float``, ``str``, lists, dictionaries, or OTIO objects such as ``RationalTime``.  Change it in place: the property itself cannot be replaced.)docstring")
        .def_property(
            "name",
            [](SOWithMetadata* so) { return plain_string(so->name()); },
            &SOWithMetadata::set_name,
            R"docstring(Human-readable name of this object, for example a clip or track name.  Empty by default.  It does not need to be unique.)docstring");
}

static void
define_bases2(py::module m)
{
    MarkerVectorProxy::define_py_class(m, "MarkerVector");
    EffectVectorProxy::define_py_class(m, "EffectVector");

    py::class_<Color>(
        m,
        "Color",
        py::dynamic_attr(),
        R"docstring(:class:`Color` is a definition of red, green, blue, and alpha double floating point values, allowing conversion between different formats. To be considered interoperable, the sRGB transfer function encoded values, ranging between zero and one, are expected to be accurate to within 1/255 of the intended value. Round-trip conversions may not be guaranteed outside that. This Color class is meant for use in user interface elements, like marker or clip coloring, NOT for image pixel content.
        

Sample Code:

.. code-block:: python

    import opentimelineio as otio

    # Create a Red color
    c = otio.core.Color.RED

    # Convert it to hex
    print(c.to_hex())                      #  #ff0000ff

    # Create a colour from hex
    d = otio.core.Color.from_hex("#FF5A5F")

    # Convert it to an RGBA integer list
    print(d.to_rgba_int_list())            # [255, 90, 95, 255] < Alpha defaults to 255 (opaque)
    
    )docstring")
        .def(
            py::init(
                [](double r, double g, double b, double a, std::string name) {
                    return new Color(r, g, b, a, name);
                }),
            "r"_a = 1.0,
            "g"_a = 1.0,
            "b"_a = 1.0,
            "a"_a = 1.0,
            py::arg_v("name"_a = std::string()))
        .def(py::self == py::self)
        .def(py::self != py::self)
        .def_property("r", &Color::r, &Color::set_r, "The red channel component of the color.  This is an sRGB-encoded float, nominally 0.0 to 1.0.")
        .def_property("g", &Color::g, &Color::set_g, "The green channel component of the color.  This is an sRGB-encoded float, nominally 0.0 to 1.0.")
        .def_property("b", &Color::b, &Color::set_b, "The blue channel component of the color.  This is an sRGB-encoded float, nominally 0.0 to 1.0.")
        .def_property("a", &Color::a, &Color::set_a, "The alpha (transparency) channel component of the color.  This value ranges from 0.0 (fully transparent) to 1.0 (fully opaque).")
        .def_property("name", &Color::name, &Color::set_name, R"docstring(Optional human-readable name for this color (for example, ``"Rausch"``).  Empty by default.
            
            Example:

            .. code-block:: json

                {
                    "OTIO_SCHEMA": "Color.1",
                    "r": 1.0,
                    "g": 0.35,
                    "b": 0.37,
                    "a": 1.0,
                    "name": "Rausch"
                }
            )docstring")

        .def("to_hex", &Color::to_hex, "Return this :class:`Color` as an 8-digit RGBA hex string with a leading ``#``, for example ``\"#ff0000ff\"`` for opaque red.  Components are converted to 8-bit integers by truncation, not rounding.")
        .def("to_rgba_int_list", &Color::to_rgba_int_list, py::arg("base") = 8, "Return this :class:`Color` as a list of integers ``[r, g, b, a]``, each scaled to the range of 0 to ``2**base - 1``.  ``base`` is the bit depth, so the default of 8 returns values from 0 to 255.  Components are converted by truncation, not rounding.")
        .def("to_abgr_int", &Color::to_abgr_int, "Return this :class:`Color` as a single 32-bit unsigned integer, with 8 bits per component in ABGR channel order.")
        .def("to_rgba_float_list", &Color::to_rgba_float_list, "Return this :class:`Color` as a list of floats ``[r, g, b, a]``.")

        .def_static("from_hex", Color::from_hex, "Create a :class:`Color` from an 8-digit RGBA hex string with a leading ``#``, for example ``\"#ff0000ff\"`` for opaque red.")
        .def_static("from_float_list", &Color::from_float_list, "Create a :class:`Color` from a list of 3 floats ``[r, g, b]`` or 4 floats ``[r, g, b, a]``. If no alpha is given, alpha is 1.0.")
        .def_static("from_int_list", &Color::from_int_list, "Create a :class:`Color` from a list of 3 integers ``[r, g, b]`` or 4 integers ``[r, g, b, a]``.  ``arg1`` is an integer of the bit depth.  If no alpha is given, alpha is 1.0.")
        .def_static("from_abgr_int", &Color::from_abgr_int, "Create a :class:`Color` from a single 32-bit unsigned integer, with 8 bits per component in ABGR channel order.")

        .def_property_readonly_static(
            "PINK",
            [](py::object) { return new Color(Color::pink); },
            py::return_value_policy::take_ownership)
        .def_property_readonly_static(
            "RED",
            [](py::object) { return new Color(Color::red); },
            py::return_value_policy::take_ownership)
        .def_property_readonly_static(
            "ORANGE",
            [](py::object) { return new Color(Color::orange); },
            py::return_value_policy::take_ownership)
        .def_property_readonly_static(
            "YELLOW",
            [](py::object) { return new Color(Color::yellow); },
            py::return_value_policy::take_ownership)
        .def_property_readonly_static(
            "GREEN",
            [](py::object) { return new Color(Color::green); },
            py::return_value_policy::take_ownership)
        .def_property_readonly_static(
            "CYAN",
            [](py::object) { return new Color(Color::cyan); },
            py::return_value_policy::take_ownership)
        .def_property_readonly_static(
            "BLUE",
            [](py::object) { return new Color(Color::blue); },
            py::return_value_policy::take_ownership)
        .def_property_readonly_static(
            "PURPLE",
            [](py::object) { return new Color(Color::purple); },
            py::return_value_policy::take_ownership)
        .def_property_readonly_static(
            "MAGENTA",
            [](py::object) { return new Color(Color::magenta); },
            py::return_value_policy::take_ownership)
        .def_property_readonly_static(
            "BLACK",
            [](py::object) { return new Color(Color::black); },
            py::return_value_policy::take_ownership)
        .def_property_readonly_static(
            "WHITE",
            [](py::object) { return new Color(Color::white); },
            py::return_value_policy::take_ownership)
        .def_property_readonly_static(
            "TRANSPARENT",
            [](py::object) { return new Color(Color::transparent); },
            py::return_value_policy::take_ownership);

    auto marker_class =
        py::class_<Marker, SOWithMetadata, managing_ptr<Marker>>(
            m,
            "Marker",
            py::dynamic_attr(),
            R"docstring(
A marker indicates a marked range of time on an item in a timeline, usually with a name, color or other metadata.

The marked range may have a zero duration. The marked range is in the owning item's time coordinate system.
)docstring")
            .def(
                py::init([](std::string          name,
                            TimeRange            marked_range,
                            std::optional<Color> color,
                            py::object           metadata,
                            std::string const&   comment) {
                    return new Marker(
                        name,
                        marked_range,
                        color,
                        py_to_any_dictionary(metadata),
                        comment);
                }),
                py::arg_v("name"_a = std::string()),
                "marked_range"_a = TimeRange(),
                "color"_a        = Color::red,
                py::arg_v("metadata"_a = py::none()),
                "comment"_a = std::string())
            .def_property(
                "color",
                &Marker::color,
                &Marker::set_color,
                "Color object assigned to this marker")
            .def_property(
                "marked_range",
                &Marker::marked_range,
                &Marker::set_marked_range,
                "Range this marker applies to, relative to the :class:`.Item` this marker is attached to (e.g. the :class:`.Clip` or :class:`.Track` that owns this marker).")
            .def_property(
                "comment",
                &Marker::comment,
                &Marker::set_comment,
                "Optional comment for this marker.");

    using SerializableCollectionIterator =
        ContainerIterator<SerializableCollection, SerializableObject*>;
    py::class_<SerializableCollectionIterator>(
        m,
        "SerializableCollectionIterator",
        py::dynamic_attr())
        .def("__iter__", &SerializableCollectionIterator::iter)
        .def("__next__", &SerializableCollectionIterator::next);

    py::class_<
        SerializableCollection,
        SOWithMetadata,
        managing_ptr<SerializableCollection>>(
        m,
        "SerializableCollection",
        py::dynamic_attr(),
        R"docstring(
A container which can hold an ordered list of any serializable objects. Note that this is not a :class:`.Composition` nor is it :class:`.Composable`.

This container approximates the concept of a bin - a collection of :class:`.SerializableObject`\s that do
not have any compositional meaning, but can serialize to/from OTIO correctly, with metadata and
a named collection.

A :class:`~SerializableCollection` is useful for serializing multiple timelines, clips, or media references to a single file.
)docstring")
        .def(
            py::init(
                [](std::string const&                              name,
                   std::optional<std::vector<SerializableObject*>> children,
                   py::object                                      metadata) {
                    return new SerializableCollection(
                        name,
                        vector_or_default<SerializableObject>(children),
                        py_to_any_dictionary(metadata));
                }),
            py::arg_v("name"_a = std::string()),
            "children"_a = py::none(),
            py::arg_v("metadata"_a = py::none()))
        .def(
            "__internal_getitem__",
            [](SerializableCollection* c, int index) {
                index = adjusted_vector_index(index, c->children());
                if (index < 0 || index >= int(c->children().size()))
                {
                    throw py::index_error();
                }
                return c->children()[index].value;
            },
            "index"_a)
        .def(
            "__internal_setitem__",
            [](SerializableCollection* c, int index, SerializableObject* item) {
                index = adjusted_vector_index(index, c->children());
                c->set_child(index, item, ErrorStatusHandler());
            },
            "index"_a,
            "item"_a)
        .def(
            "__internal_delitem__",
            [](SerializableCollection* c, int index) {
                index = adjusted_vector_index(index, c->children());
                c->remove_child(index, ErrorStatusHandler());
            },
            "index"_a)
        .def(
            "__internal_insert",
            [](SerializableCollection* c, int index, SerializableObject* item) {
                index = adjusted_vector_index(index, c->children());
                c->insert_child(index, item);
            },
            "index"_a,
            "item"_a)
        .def(
            "__len__",
            [](SerializableCollection* c) { return c->children().size(); })
        .def(
            "__iter__",
            [](SerializableCollection* c) {
                return new SerializableCollectionIterator(c);
            })
        .def(
            "find_clips",
            [](SerializableCollection*         c,
               std::optional<TimeRange> const& search_range,
               bool                            shallow_search) {
                return find_clips(c, search_range, shallow_search);
            },
            "search_range"_a   = std::nullopt,
            "shallow_search"_a = false)
        .def(
            "find_children",
            [](SerializableCollection*         c,
               py::object                      descended_from_type,
               std::optional<TimeRange> const& search_range,
               bool                            shallow_search) {
                return find_children(
                    c,
                    descended_from_type,
                    search_range,
                    shallow_search);
            },
            "descended_from_type"_a = py::none(),
            "search_range"_a        = std::nullopt,
            "shallow_search"_a      = false);
}

static void
define_items_and_compositions(py::module m)
{
    auto composable_class =
        py::class_<Composable, SOWithMetadata, managing_ptr<Composable>>(
            m,
            "Composable",
            py::dynamic_attr(),
            R"docstring(

:class:`Composable` is the base class for everything that can be a child of a :class:`~Composition`, including :class:`.Clip`, :class:`.Gap`, :class:`.Transition`, :class:`.Track` and :class:`.Stack`.  It is not usually created directly.

A :class:`Composable` belongs to at most one parent at a time.  Adding it to a second :class:`~Composition` raises a ``ValueError``.  Remove it from its current parent first, or add a copy made with :meth:`~SerializableObject.clone`.

Sample Code:

.. code-block:: python

    import opentimelineio as otio

    clip = otio.schema.Clip(name="shot_010")
    gap = otio.schema.Gap()
    track = otio.schema.Track(name="V1", children=[clip, gap])

    # Find the composition that holds an object
    print(clip.parent().name)              # V1

    # Gaps are not visible, so lower tracks show through when flattening
    print(gap.visible())                   # False

    # Transitions overlap their neighbors instead of adding time to the track
    print(otio.schema.Transition().overlapping())   # True

)docstring");

    py::class_<Item, Composable, managing_ptr<Item>>(
        m,
        "Item",
        R"docstring(
:class:`Item` is the base class for objects that take up time in a timeline, including :class:`.Clip`, :class:`.Gap`, :class:`.Track` and :class:`.Stack`.  It is not usually created directly.

An item's timing is described by a few related ranges:

* :meth:`available_range` is all of the time the item could use, such as the full length of a clip's media.
* :attr:`source_range` is the part of that time the item actually uses.  If it is ``None``, the whole available range is used.
* :meth:`trimmed_range` is the :attr:`source_range` if set, otherwise the :meth:`available_range`.  :meth:`duration` is its length.
* :meth:`range_in_parent` is where the item sits in its parent's time.

Sample Code:

.. code-block:: python

    import opentimelineio as otio

    rt = otio.opentime.RationalTime
    tr = otio.opentime.TimeRange

    # Media that is 240 frames long, starting at frame 1000
    media = otio.schema.ExternalReference(target_url="shot_010.mov")
    media.available_range = tr(rt(1000, 24), rt(240, 24))
    clip = otio.schema.Clip(name="shot_010", media_reference=media)

    # Use 48 frames of the media, starting at frame 1010
    clip.source_range = tr(rt(1010, 24), rt(48, 24))
    print(clip.duration())                  # RationalTime(48, 24)

    # Place the clip on a track, after a 24 frame gap
    gap = otio.schema.Gap(duration=rt(24, 24))
    track = otio.schema.Track(children=[gap, clip])
    print(clip.range_in_parent())
    # TimeRange(RationalTime(24, 24), RationalTime(48, 24))

    # Convert frame 1010 of the clip into the track's time
    print(clip.transformed_time(rt(1010, 24), track))   # RationalTime(24, 24)

)docstring",
        py::dynamic_attr())
        .def(
            py::init([](std::string                         name,
                        std::optional<TimeRange>            source_range,
                        std::optional<std::vector<Effect*>> effects,
                        std::optional<std::vector<Marker*>> markers,
                        py::bool_                           enabled,
                        std::optional<Color>                color,
                        py::object                          metadata) {
                return new Item(
                    name,
                    source_range,
                    py_to_any_dictionary(metadata),
                    vector_or_default<Effect>(effects),
                    vector_or_default<Marker>(markers),
                    enabled,
                    color);
            }),
            py::arg_v("name"_a = std::string()),
            "source_range"_a = std::nullopt,
            "effects"_a      = py::none(),
            "markers"_a      = py::none(),
            "enabled"_a      = true,
            "color"_a        = std::nullopt,
            py::arg_v("metadata"_a = py::none()))
        .def_property(
            "enabled",
            &Item::enabled,
            &Item::set_enabled,
            "If true, an Item contributes to compositions. For example, when an audio/video clip is ``enabled=false`` the clip is muted/hidden on the timeline.")
        .def_property(
            "source_range",
            &Item::source_range,
            &Item::set_source_range,
            R"docstring(The part of the ``available_range()`` this item uses, as a ``TimeRange``, or ``None`` to use all of it.  Its start time is in the item's own time, for example a frame number in a clip's media.

Example:

.. code-block:: json

    {
        "source_range": {
            "OTIO_SCHEMA": "TimeRange.1",
            "duration": {
                "OTIO_SCHEMA": "RationalTime.1",
                "rate": 24.0,
                "value": 48.0
            },
            "start_time": {
                "OTIO_SCHEMA": "RationalTime.1",
                "rate": 24.0,
                "value": 1010.0
            }
        }
    }
)docstring")
        .def_property("color", &Item::color, &Item::set_color, "Optional ``Color`` used to display this item in a user interface, or ``None``.  It has no effect on the image.")
        .def(
            "available_range",
            [](Item* item) {
                return item->available_range(ErrorStatusHandler());
            },
            "Return all of the time this item could use, as a :class:`~opentimelineio.opentime.TimeRange`.  For a :class:`.Clip` this comes from its media reference, and for a :class:`~Composition` from its children.  Raises ``NotImplementedError`` on a plain :class:`Item`.")
        .def(
            "trimmed_range",
            [](Item* item) {
                return item->trimmed_range(ErrorStatusHandler());
            },
            "Return the time this item uses: its :attr:`source_range` if set, otherwise its :meth:`available_range`.")
        .def_property_readonly(
            "markers",
            [](Item* item) { return ((MarkerVectorProxy*) &item->markers()); },
            "The list of ``Marker`` objects attached to this item.  Marker ranges are in the item's own time, the same as ``source_range``.")
        .def_property_readonly(
            "effects",
            [](Item* item) { return ((EffectVectorProxy*) &item->effects()); },
            "The list of ``Effect`` objects applied to this item, such as time warps.")
        .def(
            "duration",
            [](Item* item) { return item->duration(ErrorStatusHandler()); },
            "Return the length of :meth:`trimmed_range` as a :class:`~opentimelineio.opentime.RationalTime`.")
        .def(
            "visible_range",
            [](Item* item) {
                return item->visible_range(ErrorStatusHandler());
            },
            "Return the :meth:`trimmed_range`, extended by any handles needed by a neighboring :class:`.Transition` in the parent.  This is the range of media that must be available to play the item, including its transitions.")
        .def(
            "trimmed_range_in_parent",
            [](Item* item) {
                return item->trimmed_range_in_parent(ErrorStatusHandler());
            },
            "Return :meth:`range_in_parent`, trimmed to the parent's :attr:`source_range`.  Returns ``None`` if the item is entirely outside it.  Raises :class:`~opentimelineio.exceptions.NotAChildError` if the item has no parent.")
        .def(
            "range_in_parent",
            [](Item* item) {
                return item->range_in_parent(ErrorStatusHandler());
            },
            "Return where this item sits in its parent's time, as a :class:`~opentimelineio.opentime.TimeRange`.  Raises :class:`~opentimelineio.exceptions.NotAChildError` if the item has no parent.")
        .def(
            "transformed_time",
            [](Item* item, RationalTime t, Item* to_item) {
                return item->transformed_time(t, to_item, ErrorStatusHandler());
            },
            "time"_a,
            "to_item"_a,
            "Convert ``time`` from this item's time into the time of ``to_item``.  Both items must be in the same hierarchy.  If ``to_item`` is ``None``, ``time`` is returned unchanged.")
        .def(
            "transformed_time_range",
            [](Item* item, TimeRange time_range, Item* to_item) {
                return item->transformed_time_range(
                    time_range,
                    to_item,
                    ErrorStatusHandler());
            },
            "time_range"_a,
            "to_item"_a,
            "Convert ``time_range`` from this item's time into the time of ``to_item``.  Only the start time is converted; the duration is unchanged.")
        .def_property_readonly("available_image_bounds", [](Item* item) {
            return item->available_image_bounds(ErrorStatusHandler());
        }, "The spatial bounds of this item's image, as a :class:`~opentimelineio.schema.Box2d`.  For a :class:`.Clip` this comes from its media reference.  Raises ``NotImplementedError`` on a plain :class:`Item`.");

    auto transition_class =
        py::class_<Transition, Composable, managing_ptr<Transition>>(
            m,
            "Transition",
            py::dynamic_attr(),
            "Represents a transition between the two adjacent items in a :class:`.Track`. For example, a cross dissolve or wipe.")
            .def(
                py::init([](std::string const& name,
                            std::string const& transition_type,
                            RationalTime       in_offset,
                            RationalTime       out_offset,
                            py::object         metadata,
                            py::bool_            enabled) {
                    return new Transition(
                        name,
                        transition_type,
                        in_offset,
                        out_offset,
                        py_to_any_dictionary(metadata),
                        enabled);
                }),
                py::arg_v("name"_a = std::string()),
                "transition_type"_a = std::string(),
                "in_offset"_a       = RationalTime(),
                "out_offset"_a      = RationalTime(),
                py::arg_v("metadata"_a = py::none()),
                "enabled"_a = true)
            .def_property(
                "transition_type",
                &Transition::transition_type,
                &Transition::set_transition_type,
                "Kind of transition, as defined by the :class:`Type` enum.")
            .def_property(
                "in_offset",
                &Transition::in_offset,
                &Transition::set_in_offset,
                "Amount of the previous clip this transition overlaps, exclusive.")
            .def_property(
                "out_offset",
                &Transition::out_offset,
                &Transition::set_out_offset,
                "Amount of the next clip this transition overlaps, exclusive.")
            .def_property(
                "enabled",
                &Transition::enabled,
                &Transition::set_enabled,
                "If true, a Transition contributes to compositions. For example, when a transition is ``enabled=false`` the transition is ignored and the adjacent clips are cut together with no transition.")
            .def(
                "duration",
                [](Transition* t) { return t->duration(ErrorStatusHandler()); })
            .def(
                "range_in_parent",
                [](Transition* t) {
                    return t->range_in_parent(ErrorStatusHandler());
                },
                "Find and return the range of this item in the parent.")
            .def(
                "trimmed_range_in_parent",
                [](Transition* t) {
                    return t->trimmed_range_in_parent(ErrorStatusHandler());
                },
                "Find and return the timmed range of this item in the parent.");

    py::class_<Transition::Type>(transition_class, "Type", R"docstring(
Enum encoding types of transitions.

Other effects are handled by the :class:`Effect` class.
)docstring")
        .def_property_readonly_static(
            "SMPTE_Dissolve",
            [](py::object /* self */) {
                return Transition::Type::SMPTE_Dissolve;
            })
        .def_property_readonly_static("Custom", [](py::object /* self */) {
            return Transition::Type::Custom;
        });

    py::class_<Gap, Item, managing_ptr<Gap>>(m, "Gap", py::dynamic_attr())
        .def(
            py::init([](std::string                         name,
                        TimeRange                           source_range,
                        std::optional<std::vector<Effect*>> effects,
                        std::optional<std::vector<Marker*>> markers,
                        py::object                          metadata) {
                return new Gap(
                    source_range,
                    name,
                    vector_or_default<Effect>(effects),
                    vector_or_default<Marker>(markers),
                    py_to_any_dictionary(metadata));
            }),
            py::arg_v("name"_a = std::string()),
            "source_range"_a = TimeRange(),
            "effects"_a      = py::none(),
            "markers"_a      = py::none(),
            py::arg_v("metadata"_a = py::none()))
        .def(
            py::init([](std::string                         name,
                        RationalTime                        duration,
                        std::optional<std::vector<Effect*>> effects,
                        std::optional<std::vector<Marker*>> markers,
                        py::object                          metadata) {
                return new Gap(
                    duration,
                    name,
                    vector_or_default<Effect>(effects),
                    vector_or_default<Marker>(markers),
                    py_to_any_dictionary(metadata));
            }),
            py::arg_v("name"_a = std::string()),
            "duration"_a = RationalTime(),
            "effects"_a  = py::none(),
            "markers"_a  = py::none(),
            py::arg_v("metadata"_a = py::none()));

    auto clip_class =
        py::class_<Clip, Item, managing_ptr<Clip>>(
            m,
            "Clip",
            py::dynamic_attr(),
            R"docstring(
A :class:`~Clip` is a segment of editable media (usually audio or video).

Contains a :class:`.MediaReference` and a trim on that media reference.
)docstring")
            .def(
                py::init([](std::string                         name,
                            MediaReference*                     media_reference,
                            std::optional<TimeRange>            source_range,
                            py::object                          metadata,
                            std::optional<std::vector<Effect*>> effects,
                            std::optional<std::vector<Marker*>> markers,
                            const std::string&   active_media_reference,
                            std::optional<Color> color) {
                    return new Clip(
                        name,
                        media_reference,
                        source_range,
                        py_to_any_dictionary(metadata),
                        vector_or_default<Effect>(effects),
                        vector_or_default<Marker>(markers),
                        active_media_reference,
                        color);
                }),
                py::arg_v("name"_a = std::string()),
                "media_reference"_a = nullptr,
                "source_range"_a    = std::nullopt,
                py::arg_v("metadata"_a = py::none()),
                "effects"_a = py::none(),
                "markers"_a = py::none(),
                "active_media_reference"_a =
                    std::string(Clip::default_media_key),
                "color"_a = std::nullopt)
            .def_property_readonly_static(
                "DEFAULT_MEDIA_KEY",
                [](py::object /* self */) { return Clip::default_media_key; })
            .def_property(
                "media_reference",
                &Clip::media_reference,
                &Clip::set_media_reference)
            .def_property(
                "active_media_reference_key",
                &Clip::active_media_reference_key,
                [](Clip* clip, std::string const& new_active_key) {
                    clip->set_active_media_reference_key(
                        new_active_key,
                        ErrorStatusHandler());
                })
            .def_property("color", &Clip::color, &Clip::set_color)
            .def("media_references", &Clip::media_references)
            .def(
                "set_media_references",
                [](Clip*                        clip,
                   Clip::MediaReferences const& media_references,
                   std::string const&           new_active_key) {
                    clip->set_media_references(
                        media_references,
                        new_active_key,
                        ErrorStatusHandler());
                });

    using CompositionIterator = ContainerIterator<Composition, Composable*>;
    py::class_<CompositionIterator>(m, "CompositionIterator")
        .def("__iter__", &CompositionIterator::iter)
        .def("__next__", &CompositionIterator::next);

    py::class_<Composition, Item, managing_ptr<Composition>>(
        m,
        "Composition",
        py::dynamic_attr(),
        R"docstring(
:class:`.Composition` is the base class for an :class:`~Item` that contains :class:`~Composable`\s.

Should be subclassed (for example by :class:`.Track` and :class:`.Stack`), not used directly.

A :class:`Composition` behaves like a Python list of its children: it supports ``len()``, indexing, slicing, iteration, ``in``, ``append()``, ``extend()``, ``insert()``, ``pop()`` and ``del``.  Each child can belong to only one :class:`Composition` at a time (see :class:`~Composable`).

Subclasses decide how children are laid out in time.  A :class:`.Track` plays its children one after another, and a :class:`.Stack` layers them on top of each other.  The range methods, such as :meth:`range_of_child_at_index` and :meth:`range_of_all_children`, raise ``NotImplementedError`` on a plain :class:`Composition`.

Sample Code:

.. code-block:: python

    import opentimelineio as otio

    rt = otio.opentime.RationalTime
    tr = otio.opentime.TimeRange

    # Two clips: 48 frames and 24 frames at 24 fps
    shot_a = otio.schema.Clip(name="shot_010")
    shot_a.source_range = tr(rt(0, 24), rt(48, 24))
    shot_b = otio.schema.Clip(name="shot_020")
    shot_b.source_range = tr(rt(0, 24), rt(24, 24))

    # Track is a Composition, and behaves like a list of its children
    track = otio.schema.Track(name="V1", children=[shot_a])
    track.append(shot_b)
    print(len(track))                               # 2

    # Find where a child sits in the track: starts at frame 48, lasts 24 frames
    print(track.range_of_child(shot_b))
    # TimeRange(RationalTime(48, 24), RationalTime(24, 24))

    # Find the child at a given time
    print(track.child_at_time(rt(60, 24)).name)     # shot_020

    # Search through nested compositions
    stack = otio.schema.Stack(children=[track])
    print([c.name for c in stack.find_clips()])     # ['shot_010', 'shot_020']

)docstring")
        .def(
            py::init([](std::string                             name,
                        std::optional<std::vector<Composable*>> children,
                        std::optional<TimeRange>                source_range,
                        py::object                              metadata) {
                Composition* c = new Composition(
                    name,
                    source_range,
                    py_to_any_dictionary(metadata));
                c->set_children(
                    vector_or_default<Composable>(children),
                    ErrorStatusHandler());
                return c;
            }),
            py::arg_v("name"_a = std::string()),
            "children"_a     = py::none(),
            "source_range"_a = std::nullopt,
            py::arg_v("metadata"_a = py::none()))
        .def_property_readonly(
            "composition_kind",
            &Composition::composition_kind,
            "The kind of composition as a string: ``\"Track\"``, ``\"Stack\"``, or ``\"Composition\"`` for the base class.")
        .def("is_parent_of", &Composition::is_parent_of, "other"_a, "Return ``True`` if this composition contains ``other`` at any depth, not only as a direct child.")
        .def(
            "range_of_child_at_index",
            [](Composition* c, int index) {
                return c->range_of_child_at_index(index, ErrorStatusHandler());
            },
            "index"_a,
            "Return the range of the child at ``index``, in this composition's time space.  The range is not trimmed by this composition's :attr:`~Item.source_range`.")
        .def(
            "trimmed_range_of_child_at_index",
            [](Composition* c, int index) {
                return c->trimmed_range_of_child_at_index(
                    index,
                    ErrorStatusHandler());
            },
            "index"_a,
            "Return the range of the child at ``index``, in this composition's time space, trimmed to this composition's :attr:`~Item.source_range`.")
        .def(
            "range_of_child",
            [](Composition* c, Composable* child, Composable* /* ignored */) {
                return c->range_of_child(child, ErrorStatusHandler());
            },
            "child"_a,
            "reference_space"_a = nullptr,
            "Return the range of ``child`` in this composition's time space.  ``child`` can be nested at any depth.  The ``reference_space`` argument is currently ignored.")
        .def(
            "trimmed_range_of_child",
            [](Composition* c, Composable* child, Composable* /* ignored */) {
                return c->trimmed_range_of_child(child, ErrorStatusHandler());
            },
            "child"_a,
            "reference_space"_a = nullptr,
            "Return the range of ``child`` in this composition's time space, trimmed to this composition's :attr:`~Item.source_range`.  Returns ``None`` if the child is entirely outside the source range.  The ``reference_space`` argument is currently ignored.")
        .def(
            "trimmed_child_range",
            &Composition::trim_child_range,
            "child_range"_a,
            "Alias for :meth:`trim_child_range`.")
        .def(
            "trim_child_range",
            &Composition::trim_child_range,
            "child_range"_a,
            "Return ``child_range`` trimmed to this composition's :attr:`~Item.source_range`, or ``None`` if they don't overlap.  If there is no source range, ``child_range`` is returned unchanged.")
        .def(
            "range_of_all_children",
            [](Composition* t) {
                py::dict d;
                for (auto e: t->range_of_all_children(ErrorStatusHandler()))
                {
                    d[py::cast(e.first)] = py::cast(e.second);
                }
                return d;
            },
            "Return a dictionary that maps each direct child to its range in this composition's time space.")
        .def(
            "child_at_time",
            [](Composition*        t,
               RationalTime const& search_time,
               bool                shallow_search) {
                auto result = t->child_at_time(
                    search_time,
                    ErrorStatusHandler(),
                    shallow_search);
                return result.value;
            },
            "search_time"_a,
            "shallow_search"_a = false,
            R"docstring(Return the child at ``search_time``, or ``None`` if there isn't one.

If the child found is itself a :class:`Composition`, the search continues inside it and returns the deepest match.  Set ``shallow_search`` to ``True`` to return the direct child instead.  When children overlap, such as a :class:`.Transition` and a clip, the first one in order is returned.)docstring")
        .def(
            "children_in_range",
            [](Composition* t, TimeRange const& search_range) {
                std::vector<SerializableObject*> l;
                for (const auto& child:
                     t->children_in_range(search_range, ErrorStatusHandler()))
                {
                    l.push_back(child.value);
                }
                return l;
            },
            "search_range"_a,
            "Return a list of the direct children whose ranges overlap ``search_range``.  Nested compositions are not searched; use :meth:`find_children` for that.")
        .def(
            "find_children",
            [](Composition*                    c,
               py::object                      descended_from_type,
               std::optional<TimeRange> const& search_range,
               bool                            shallow_search) {
                return find_children(
                    c,
                    descended_from_type,
                    search_range,
                    shallow_search);
            },
            "descended_from_type"_a = py::none(),
            "search_range"_a        = std::nullopt,
            "shallow_search"_a      = false,
            R"docstring(Return a list of the children of this composition, searching nested compositions as well.

``descended_from_type`` limits the results to instances of that class, for example :class:`.Transition`.  ``search_range`` limits the results to children that overlap that range.  Set ``shallow_search`` to ``True`` to search only the direct children.)docstring")
        .def(
            "find_clips",
            [](Composition*                    c,
               std::optional<TimeRange> const& search_range,
               bool                            shallow_search) {
                return find_clips(c, search_range, shallow_search);
            },
            "search_range"_a   = std::nullopt,
            "shallow_search"_a = false,
            "Return a list of every :class:`.Clip` in this composition, searching nested compositions as well.  Takes the same ``search_range`` and ``shallow_search`` arguments as :meth:`find_children`.")
        .def(
            "handles_of_child",
            [](Composition* c, Composable* child) {
                auto result = c->handles_of_child(child, ErrorStatusHandler());
                return py::make_tuple(
                    py::cast(result.first),
                    py::cast(result.second));
            },
            "child"_a,
            "Return the ``(in_handle, out_handle)`` of ``child`` as a tuple of :class:`~opentimelineio.opentime.RationalTime` or ``None``.  In a :class:`.Track`, a child's handles come from any :class:`.Transition` next to it.  A plain :class:`Composition` returns ``(None, None)``.")
        .def("has_clips", &Composition::has_clips, "Return ``True`` if this composition contains at least one :class:`.Clip` at any depth.")
        .def(
            "__internal_getitem__",
            [](Composition* c, int index) {
                index = adjusted_vector_index(index, c->children());
                if (index < 0 || index >= int(c->children().size()))
                {
                    throw py::index_error();
                }
                return c->children()[index].value;
            },
            "index"_a)
        .def(
            "__internal_setitem__",
            [](Composition* c, int index, Composable* composable) {
                index = adjusted_vector_index(index, c->children());
                c->set_child(index, composable, ErrorStatusHandler());
            },
            "index"_a,
            "item"_a)
        .def(
            "__internal_delitem__",
            [](Composition* c, int index) {
                index = adjusted_vector_index(index, c->children());
                c->remove_child(index, ErrorStatusHandler());
            },
            "index"_a)
        .def(
            "__internal_insert",
            [](Composition* c, int index, Composable& composable) {
                index = adjusted_vector_index(index, c->children());
                c->insert_child(index, &composable, ErrorStatusHandler());
            },
            "index"_a,
            "item"_a)
        .def("__contains__", &Composition::has_child, "composable"_a)
        .def("__len__", [](Composition* c) { return c->children().size(); })
        .def("__iter__", [](Composition* c) {
            return new CompositionIterator(c);
        });

    composable_class
        .def(
            py::init([](std::string const& name, py::object metadata) {
                return new Composable(name, py_to_any_dictionary(metadata));
            }),
            py::arg_v("name"_a = std::string()),
            py::arg_v("metadata"_a = py::none()))
        .def("parent", &Composable::parent, "Return the :class:`~Composition` that contains this object, or ``None`` if it has no parent.")
        .def("visible", &Composable::visible, R"docstring(Return ``True`` if this object hides the objects beneath it when a :class:`.Stack` is flattened.

The default is ``True``.  :class:`~Item` returns the value of its :attr:`~Item.enabled` property, and :class:`.Gap` always returns ``False``, so a lower track shows through it.)docstring")
        .def("overlapping", &Composable::overlapping, R"docstring(Return ``True`` if this object overlaps its neighbors in a :class:`.Track` instead of adding to the track's duration.

The default is ``False``.  :class:`.Transition` for example, returns ``True``.)docstring");

    auto track_class = py::class_<Track, Composition, managing_ptr<Track>>(
        m,
        "Track",
        py::dynamic_attr(),
        R"docstring(
A :class:`Track` is a :class:`~Composition` that plays its children one after another, such as a single video or audio track in a video editing applications.  Its children are usually :class:`.Clip`, :class:`.Gap`, :class:`.Transition` and nested :class:`.Stack` objects.

The track's duration is the sum of its children's durations.  A :class:`.Transition` overlaps the items on either side of it, so it does not add to the duration.  To leave empty time on a track, add a :class:`.Gap`.

:attr:`kind` says what the track holds.  Use :attr:`Track.Kind.Video` (``"Video"``, the default) or :attr:`Track.Kind.Audio` (``"Audio"``).  Other strings are allowed, but tools may not recognize them.

As with any :class:`~Item`, setting :attr:`~Item.source_range` trims the track to part of its children's time.

Sample Code:

.. code-block:: python

    import opentimelineio as otio

    rt = otio.opentime.RationalTime
    tr = otio.opentime.TimeRange

    # Two clips: 48 frames and 24 frames at 24 fps, with a dissolve between them
    shot_a = otio.schema.Clip(name="shot_010", source_range=tr(rt(0, 24), rt(48, 24)))
    shot_b = otio.schema.Clip(name="shot_020", source_range=tr(rt(0, 24), rt(24, 24)))
    dissolve = otio.schema.Transition(in_offset=rt(6, 24), out_offset=rt(6, 24))

    track = otio.schema.Track(name="V1", children=[shot_a, dissolve, shot_b])
    print(track.kind)                                   # Video

    # The transition does not add to the duration
    print(track.duration())                             # RationalTime(72, 24)

    # Find the items on either side of the transition
    before, after = track.neighbors_of(dissolve)
    print(before.name, after.name)                      # shot_010 shot_020

    # An audio track
    audio = otio.schema.Track(name="A1", kind=otio.schema.Track.Kind.Audio)
    print(audio.kind)                                   # Audio
)docstring");

    auto neighbor_gap_policy = py::enum_<Track::NeighborGapPolicy>(
        track_class,
        "NeighborGapPolicy",
        R"docstring(Chooses what :meth:`Track.neighbors_of` returns when a :class:`.Transition` is at the start or end of a track.

A :class:`.Transition` blends from the item before it into the item after it.  When a transition is the first child of a track, there is no item before it.  When it is the last child, there is no item after it.  This policy decides what to return for that missing neighbor:

* ``never`` (the default): return ``None``.
* ``around_transitions``: return a new :class:`.Gap`, as if the track had empty time there.  The gap is as long as the part of the transition that sits past the edge of the track: its ``in_offset`` at the start, or its ``out_offset`` at the end.  The gap is not added to the track.

The policy only matters when the item passed to :meth:`Track.neighbors_of` is a :class:`.Transition`.  For any other item, a missing neighbor is always ``None``.

Sample Code:

.. code-block:: python

    import opentimelineio as otio

    rt = otio.opentime.RationalTime
    tr = otio.opentime.TimeRange
    Policy = otio.schema.Track.NeighborGapPolicy

    # A fade in at the very start of the track, before the first clip
    fade_in = otio.schema.Transition(in_offset=rt(12, 24), out_offset=rt(12, 24))
    shot = otio.schema.Clip(name="shot_010", source_range=tr(rt(0, 24), rt(48, 24)))
    track = otio.schema.Track(children=[fade_in, shot])

    # The default policy: nothing comes before the transition
    before, after = track.neighbors_of(fade_in)
    print(before, after.name)                       # None shot_010

    # around_transitions: a 12 frame gap stands in for the missing neighbor
    before, after = track.neighbors_of(fade_in, Policy.around_transitions)
    print(type(before).__name__, before.duration()) # Gap RationalTime(12, 24)

    # The track itself is unchanged
    print(len(track))                               # 2

    # Each policy has a name and an integer value
    print(Policy.around_transitions.name, Policy.around_transitions.value)
    # around_transitions 1
)docstring")
        .value(
            "around_transitions",
            Track::NeighborGapPolicy::around_transitions,
            "Return a new :class:`.Gap` for a missing neighbor of a :class:`.Transition`.")
        .value(
            "never",
            Track::NeighborGapPolicy::never,
            "Return ``None`` for a missing neighbor.  The default.");

    {
        // Replace pybind11's undocumented ``name`` and ``value`` properties
        // with documented ones that use the same getters.
        auto property = py::module_::import("builtins").attr("property");
        neighbor_gap_policy.attr("name") = property(
            neighbor_gap_policy.attr("name").attr("fget"),
            py::none(),
            py::none(),
            "The policy's name as a string, for example ``\"never\"``.");
        neighbor_gap_policy.attr("value") = property(
            neighbor_gap_policy.attr("value").attr("fget"),
            py::none(),
            py::none(),
            "The policy's integer value: ``0`` for ``never``, ``1`` for ``around_transitions``.");
    }

    track_class
        .def(
            py::init([](std::string                             name,
                        std::optional<std::vector<Composable*>> children,
                        std::optional<TimeRange> const&         source_range,
                        std::string const&                      kind,
                        py::object                              metadata,
                        std::optional<Color>                    color) {
                auto composable_children =
                    vector_or_default<Composable>(children);
                Track* t = new Track(
                    name,
                    source_range,
                    kind,
                    py_to_any_dictionary(metadata),
                    color);
                if (!composable_children.empty())
                    t->set_children(composable_children, ErrorStatusHandler());
                return t;
            }),
            py::arg_v("name"_a = std::string()),
            "children"_a     = py::none(),
            "source_range"_a = std::nullopt,
            "kind"_a         = std::string(Track::Kind::video),
            py::arg_v("metadata"_a = py::none()),
            "color"_a = std::nullopt)
        .def_property(
            "kind",
            &Track::kind,
            &Track::set_kind,
            R"docstring(What the track holds, as a string.  Usually ``"Video"`` (:attr:`Track.Kind.Video`, the default) or ``"Audio"`` (:attr:`Track.Kind.Audio`).)docstring")
        .def_property(
            "color",
            &Track::color,
            &Track::set_color,
            "Optional ``Color`` used to display this item in a user interface, or ``None``.  It has no effect on the image.")
        .def(
            "neighbors_of",
            [](Track* t, Composable* item, Track::NeighborGapPolicy policy) {
                auto result =
                    t->neighbors_of(item, ErrorStatusHandler(), policy);
                return py::make_tuple(
                    py::cast(result.first.take_value()),
                    py::cast(result.second.take_value()));
            },
            "item"_a,
            "policy"_a = Track::NeighborGapPolicy::never,
            R"docstring(Return the children just before and just after ``item``, as a ``(before, after)`` tuple.

If ``item`` is the first or last child, the missing neighbor is ``None``, unless ``policy`` is :attr:`NeighborGapPolicy.around_transitions` and ``item`` is a :class:`.Transition`.  Raises an error if ``item`` is not a child of this track.

:param item: A child of this track.
:param policy: A :class:`NeighborGapPolicy`.  Defaults to :attr:`NeighborGapPolicy.never`.)docstring");

    py::class_<Track::Kind>(
        track_class,
        "Kind",
        R"docstring(Standard values for :attr:`Track.kind`: ``Track.Kind.Video`` is ``"Video"`` and ``Track.Kind.Audio`` is ``"Audio"``.  Also available as ``otio.schema.TrackKind``.)docstring")
        .def_property_readonly_static(
            "Audio",
            [](py::object /* self */) { return Track::Kind::audio; })
        .def_property_readonly_static("Video", [](py::object /* self */) {
            return Track::Kind::video;
        });

    py::class_<Stack, Composition, managing_ptr<Stack>>(
        m,
        "Stack",
        py::dynamic_attr())
        .def(
            py::init([](std::string                             name,
                        std::optional<std::vector<Composable*>> children,
                        std::optional<TimeRange> const&         source_range,
                        std::optional<std::vector<Marker*>>     markers,
                        std::optional<std::vector<Effect*>>     effects,
                        py::object                              metadata) {
                auto composable_children =
                    vector_or_default<Composable>(children);
                Stack* s = new Stack(
                    name,
                    source_range,
                    py_to_any_dictionary(metadata),
                    vector_or_default<Effect>(effects),
                    vector_or_default<Marker>(markers));
                if (!composable_children.empty())
                {
                    s->set_children(composable_children, ErrorStatusHandler());
                }
                return s;
            }),
            py::arg_v("name"_a = std::string()),
            "children"_a     = py::none(),
            "source_range"_a = std::nullopt,
            "markers"_a      = py::none(),
            "effects"_a      = py::none(),
            py::arg_v("metadata"_a = py::none()));

    py::class_<
        Timeline,
        SerializableObjectWithMetadata,
        managing_ptr<Timeline>>(m, "Timeline", py::dynamic_attr())
        .def(
            py::init([](std::string                             name,
                        std::optional<std::vector<Composable*>> children,
                        std::optional<RationalTime> global_start_time,
                        py::object                  metadata) {
                auto composable_children =
                    vector_or_default<Composable>(children);
                Timeline* t = new Timeline(
                    name,
                    global_start_time,
                    py_to_any_dictionary(metadata));
                if (!composable_children.empty())
                    t->tracks()->set_children(
                        composable_children,
                        ErrorStatusHandler());
                return t;
            }),
            py::arg_v("name"_a = std::string()),
            "tracks"_a            = py::none(),
            "global_start_time"_a = std::nullopt,
            py::arg_v("metadata"_a = py::none()))
        .def_property(
            "global_start_time",
            &Timeline::global_start_time,
            &Timeline::set_global_start_time)
        .def_property("tracks", &Timeline::tracks, &Timeline::set_tracks)
        .def(
            "duration",
            [](Timeline* t) { return t->duration(ErrorStatusHandler()); })
        .def(
            "range_of_child",
            [](Timeline* t, Composable* child) {
                return t->range_of_child(child, ErrorStatusHandler());
            })
        .def("video_tracks", &Timeline::video_tracks)
        .def("audio_tracks", &Timeline::audio_tracks)
        .def(
            "find_clips",
            [](Timeline*                       t,
               std::optional<TimeRange> const& search_range,
               bool                            shallow_search) {
                return find_clips(t, search_range, shallow_search);
            },
            "search_range"_a   = std::nullopt,
            "shallow_search"_a = false)
        .def(
            "find_children",
            [](Timeline*                       t,
               py::object                      descended_from_type,
               std::optional<TimeRange> const& search_range,
               bool                            shallow_search) {
                return find_children(
                    t,
                    descended_from_type,
                    search_range,
                    shallow_search);
            },
            "descended_from_type"_a = py::none(),
            "search_range"_a        = std::nullopt,
            "shallow_search"_a      = false);
}

static void
define_effects(py::module m)
{
    py::class_<Effect, SOWithMetadata, managing_ptr<Effect>>(
        m,
        "Effect",
        py::dynamic_attr())
        .def(
            py::init([](std::string name,
                        std::string effect_name,
                        py::object  metadata,
                        py::bool_   enabled) {
                return new Effect(
                    name,
                    effect_name,
                    py_to_any_dictionary(metadata),
                    enabled);
            }),
            py::arg_v("name"_a = std::string()),
            "effect_name"_a = std::string(),
            py::arg_v("metadata"_a = py::none()),
            "enabled"_a = true)
        .def_property(
            "effect_name",
            &Effect::effect_name,
            &Effect::set_effect_name)
        .def_property(
            "enabled",
            &Effect::enabled,
            &Effect::set_enabled,
            "If true, the Effect is applied. If false, the Effect is omitted.");

    py::class_<TimeEffect, Effect, managing_ptr<TimeEffect>>(
        m,
        "TimeEffect",
        py::dynamic_attr(),
        "Base class for all effects that alter the timing of an item.")
        .def(
            py::init([](std::string name,
                        std::string effect_name,
                        py::object  metadata) {
                return new TimeEffect(
                    name,
                    effect_name,
                    py_to_any_dictionary(metadata));
            }),
            py::arg_v("name"_a = std::string()),
            "effect_name"_a = std::string(),
            py::arg_v("metadata"_a = py::none()));

    py::class_<LinearTimeWarp, TimeEffect, managing_ptr<LinearTimeWarp>>(
        m,
        "LinearTimeWarp",
        py::dynamic_attr(),
        R"docstring(
A time warp that applies a linear speed up or slow down across the entire clip.
)docstring")
        .def(
            py::init(
                [](std::string name, double time_scalar, py::object metadata) {
                    return new LinearTimeWarp(
                        name,
                        "LinearTimeWarp",
                        time_scalar,
                        py_to_any_dictionary(metadata));
                }),
            py::arg_v("name"_a = std::string()),
            "time_scalar"_a = 1.0,
            py::arg_v("metadata"_a = py::none()))
        .def_property(
            "time_scalar",
            &LinearTimeWarp::time_scalar,
            &LinearTimeWarp::set_time_scalar,
            R"docstring(
Linear time scalar applied to clip. 2.0 means the clip occupies half the time in the parent item, i.e. plays at double speed,
0.5 means the clip occupies twice the time in the parent item, i.e. plays at half speed.

Note that adjusting the time_scalar of a :class:`~LinearTimeWarp` does not affect the duration of the item this effect is attached to.
Instead it affects the speed of the media displayed within that item.
)docstring");

    py::class_<FreezeFrame, LinearTimeWarp, managing_ptr<FreezeFrame>>(
        m,
        "FreezeFrame",
        py::dynamic_attr(),
        "Hold the first frame of the clip for the duration of the clip.")
        .def(
            py::init([](std::string name, py::object metadata) {
                return new FreezeFrame(name, py_to_any_dictionary(metadata));
            }),
            py::arg_v("name"_a = std::string()),
            py::arg_v("metadata"_a = py::none()));
}

static void
define_media_references(py::module m)
{
    py::class_<MediaReference, SOWithMetadata, managing_ptr<MediaReference>>(
        m,
        "MediaReference",
        py::dynamic_attr())
        .def(
            py::init([](std::string              name,
                        std::optional<TimeRange> available_range,
                        py::object               metadata,
                        std::optional<IMATH_NAMESPACE::Box2d> const&
                            available_image_bounds) {
                return new MediaReference(
                    name,
                    available_range,
                    py_to_any_dictionary(metadata),
                    available_image_bounds);
            }),
            py::arg_v("name"_a = std::string()),
            "available_range"_a = std::nullopt,
            py::arg_v("metadata"_a = py::none()),
            "available_image_bounds"_a = std::nullopt)

        .def_property(
            "available_range",
            &MediaReference::available_range,
            &MediaReference::set_available_range)
        .def_property(
            "available_image_bounds",
            &MediaReference::available_image_bounds,
            &MediaReference::set_available_image_bounds)
        .def_property_readonly(
            "is_missing_reference",
            &MediaReference::is_missing_reference);

    py::class_<
        GeneratorReference,
        MediaReference,
        managing_ptr<GeneratorReference>>(
        m,
        "GeneratorReference",
        py::dynamic_attr())
        .def(
            py::init([](std::string                     name,
                        std::string                     generator_kind,
                        std::optional<TimeRange> const& available_range,
                        py::object                      parameters,
                        py::object                      metadata,
                        std::optional<IMATH_NAMESPACE::Box2d> const&
                            available_image_bounds) {
                return new GeneratorReference(
                    name,
                    generator_kind,
                    available_range,
                    py_to_any_dictionary(parameters),
                    py_to_any_dictionary(metadata),
                    available_image_bounds);
            }),
            py::arg_v("name"_a = std::string()),
            "generator_kind"_a  = std::string(),
            "available_range"_a = std::nullopt,
            "parameters"_a      = py::none(),
            py::arg_v("metadata"_a = py::none()),
            "available_image_bounds"_a = std::nullopt)
        .def_property(
            "generator_kind",
            &GeneratorReference::generator_kind,
            &GeneratorReference::set_generator_kind)
        .def_property_readonly(
            "parameters",
            [](GeneratorReference* g) {
                auto ptr = g->parameters().get_or_create_mutation_stamp();
                return (AnyDictionaryProxy*) (ptr);
            },
            py::return_value_policy::take_ownership);

    py::class_<
        MissingReference,
        MediaReference,
        managing_ptr<MissingReference>>(
        m,
        "MissingReference",
        py::dynamic_attr(),
        R"docstring(
Represents media for which a concrete reference is missing.

Note that a :class:`~MissingReference` may have useful metadata, even if the location of the media is not known.
)docstring")
        .def(
            py::init([](std::string              name,
                        std::optional<TimeRange> available_range,
                        py::object               metadata,
                        std::optional<IMATH_NAMESPACE::Box2d> const&
                            available_image_bounds) {
                return new MissingReference(
                    name,
                    available_range,
                    py_to_any_dictionary(metadata),
                    available_image_bounds);
            }),
            py::arg_v("name"_a = std::string()),
            "available_range"_a = std::nullopt,
            py::arg_v("metadata"_a = py::none()),
            "available_image_bounds"_a = std::nullopt);

    py::class_<
        ExternalReference,
        MediaReference,
        managing_ptr<ExternalReference>>(
        m,
        "ExternalReference",
        py::dynamic_attr())
        .def(
            py::init([](std::string                     target_url,
                        std::optional<TimeRange> const& available_range,
                        py::object                      metadata,
                        std::optional<IMATH_NAMESPACE::Box2d> const&
                            available_image_bounds) {
                return new ExternalReference(
                    target_url,
                    available_range,
                    py_to_any_dictionary(metadata),
                    available_image_bounds);
            }),
            "target_url"_a      = std::string(),
            "available_range"_a = std::nullopt,
            py::arg_v("metadata"_a = py::none()),
            "available_image_bounds"_a = std::nullopt)
        .def_property(
            "target_url",
            &ExternalReference::target_url,
            &ExternalReference::set_target_url);

    auto imagesequencereference_class = py::class_<
        ImageSequenceReference,
        MediaReference,
        managing_ptr<ImageSequenceReference>>(
        m,
        "ImageSequenceReference",
        py::dynamic_attr(),
        R"docstring(
An ImageSequenceReference refers to a numbered series of single-frame image files. Each file can be referred to by a URL generated by the :class:`~ImageSequenceReference`.

Image sequences can have URLs with discontinuous frame numbers, for instance if you've only rendered every other frame in a sequence, your frame numbers may be 1, 3, 5, etc. This is configured using the ``frame_step`` attribute. In this case, the 0th image in the sequence is frame 1 and the 1st image in the sequence is frame 3. Because of this there are two numbering concepts in the image sequence, the image number and the frame number.

Frame numbers are the integer numbers used in the frame file name. Image numbers are the 0-index based numbers of the frames available in the reference. Frame numbers can be discontinuous, image numbers will always be zero to the total count of frames minus 1.

An example for 24fps media with a sample provided each frame numbered 1-1000 with a path ``/show/sequence/shot/sample_image_sequence.%04d.exr`` might be

.. code-block:: json

    {
      "available_range": {
        "start_time": {
          "value": 0,
          "rate": 24
        },
        "duration": {
          "value": 1000,
          "rate": 24
        }
      },
      "start_frame": 1,
      "frame_step": 1,
      "rate": 24,
      "target_url_base": "file:///show/sequence/shot/",
      "name_prefix": "sample_image_sequence.",
      "name_suffix": ".exr"
      "frame_zero_padding": 4,
    }

The same duration sequence but with only every 2nd frame available in the sequence would be

.. code-block:: json

    {
      "available_range": {
        "start_time": {
          "value": 0,
          "rate": 24
        },
        "duration": {
          "value": 1000,
          "rate": 24
        }
      },
      "start_frame": 1,
      "frame_step": 2,
      "rate": 24,
      "target_url_base": "file:///show/sequence/shot/",
      "name_prefix": "sample_image_sequence.",
      "name_suffix": ".exr"
      "frame_zero_padding": 4,
    }

A list of all the frame URLs in the sequence can be generated, regardless of frame step, with the following list comprehension

.. code-block:: python

    [ref.target_url_for_image_number(i) for i in range(ref.number_of_images_in_sequence())]

Negative ``start_frame`` is also handled. The above example with a ``start_frame`` of ``-1`` would yield the first three target urls as:

- ``file:///show/sequence/shot/sample_image_sequence.-0001.exr``
- ``file:///show/sequence/shot/sample_image_sequence.0000.exr``
- ``file:///show/sequence/shot/sample_image_sequence.0001.exr``
)docstring");

    py::enum_<ImageSequenceReference::MissingFramePolicy>(
        imagesequencereference_class,
        "MissingFramePolicy",
        "Behavior that should be used by applications when an image file in the sequence can't be found on disk.")
        .value(
            "error",
            ImageSequenceReference::MissingFramePolicy::error,
            "Application should stop and raise an error.")
        .value(
            "hold",
            ImageSequenceReference::MissingFramePolicy::hold,
            "Application should hold the last available frame before the missing frame.")
        .value(
            "black",
            ImageSequenceReference::MissingFramePolicy::black,
            "Application should use a black frame in place of the missing frame");

    imagesequencereference_class
        .def(
            py::init([](std::string  target_url_base,
                        std::string  name_prefix,
                        std::string  name_suffix,
                        int          start_frame,
                        int          frame_step,
                        double const rate,
                        int          frame_zero_padding,
                        ImageSequenceReference::MissingFramePolicy const
                                                        missing_frame_policy,
                        std::optional<TimeRange> const& available_range,
                        py::object                      metadata,
                        std::optional<IMATH_NAMESPACE::Box2d> const&
                            available_image_bounds) {
                return new ImageSequenceReference(
                    target_url_base,
                    name_prefix,
                    name_suffix,
                    start_frame,
                    frame_step,
                    rate,
                    frame_zero_padding,
                    missing_frame_policy,
                    available_range,
                    py_to_any_dictionary(metadata),
                    available_image_bounds);
            }),
            "target_url_base"_a    = std::string(),
            "name_prefix"_a        = std::string(),
            "name_suffix"_a        = std::string(),
            "start_frame"_a        = 1L,
            "frame_step"_a         = 1L,
            "rate"_a               = 1,
            "frame_zero_padding"_a = 0,
            "missing_frame_policy"_a =
                ImageSequenceReference::MissingFramePolicy::error,
            "available_range"_a = std::nullopt,
            py::arg_v("metadata"_a = py::none()),
            "available_image_bounds"_a = std::nullopt)
        .def_property(
            "target_url_base",
            &ImageSequenceReference::target_url_base,
            &ImageSequenceReference::set_target_url_base,
            "Everything leading up to the file name in the ``target_url``.")
        .def_property(
            "name_prefix",
            &ImageSequenceReference::name_prefix,
            &ImageSequenceReference::set_name_prefix,
            "Everything in the file name leading up to the frame number.")
        .def_property(
            "name_suffix",
            &ImageSequenceReference::name_suffix,
            &ImageSequenceReference::set_name_suffix,
            "Everything after the frame number in the file name.")
        .def_property(
            "start_frame",
            &ImageSequenceReference::start_frame,
            &ImageSequenceReference::set_start_frame,
            "The first frame number used in file names.")
        .def_property(
            "frame_step",
            &ImageSequenceReference::frame_step,
            &ImageSequenceReference::set_frame_step,
            "Step between frame numbers in file names.")
        .def_property(
            "rate",
            &ImageSequenceReference::rate,
            &ImageSequenceReference::set_rate,
            "Frame rate if every frame in the sequence were played back.")
        .def_property(
            "frame_zero_padding",
            &ImageSequenceReference::frame_zero_padding,
            &ImageSequenceReference::set_frame_zero_padding,
            "Number of digits to pad zeros out to in frame numbers.")
        .def_property(
            "missing_frame_policy",
            &ImageSequenceReference::missing_frame_policy,
            &ImageSequenceReference::set_missing_frame_policy,
            "Directive for how frames in sequence not found during playback or rendering should be handled.")
        .def(
            "end_frame",
            &ImageSequenceReference::end_frame,
            "Last frame number in the sequence based on the :attr:`rate` and :attr:`.available_range`.")
        .def(
            "number_of_images_in_sequence",
            &ImageSequenceReference::number_of_images_in_sequence,
            "Returns the number of images based on the :attr:`rate` and :attr:`.available_range`.")
        .def(
            "frame_for_time",
            [](ImageSequenceReference* seq_ref, RationalTime time) {
                return seq_ref->frame_for_time(time, ErrorStatusHandler());
            },
            "time"_a,
            "Given a :class:`.RationalTime` within the available range, returns the frame number.")
        .def(
            "target_url_for_image_number",
            [](ImageSequenceReference* seq_ref, int image_number) {
                return seq_ref->target_url_for_image_number(
                    image_number,
                    ErrorStatusHandler());
            },
            "image_number"_a,
            R"docstring(Given an image number, returns the ``target_url`` for that image.

This is roughly equivalent to:

.. code-block:: python

   f"{target_url_prefix}{(start_frame + (image_number * frame_step)):0{value_zero_padding}}{target_url_postfix}"

)docstring")
        .def(
            "presentation_time_for_image_number",
            [](ImageSequenceReference* seq_ref, int image_number) {
                return seq_ref->presentation_time_for_image_number(
                    image_number,
                    ErrorStatusHandler());
            },
            "image_number"_a,
            "Given an image number, returns the :class:`.RationalTime` at which that image should be shown in the space of :attr:`.available_range`.");
}

void
otio_serializable_object_bindings(py::module m)
{
    define_bases1(m);
    define_bases2(m);
    define_effects(m);
    define_media_references(m);
    define_items_and_compositions(m);
}
