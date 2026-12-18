# SPDX-License-Identifier: Apache-2.0
# Copyright Contributors to the OpenTimelineIO project

"""Core implementation details and wrappers around the C++ library"""

from .. _otio import ( # noqa
    # errors
    CannotComputeAvailableRangeError,

    # classes
    Color,
    Composable,
    Composition,
    Item,
    MediaReference,
    SerializableObject,
    SerializableObjectWithMetadata,
    Track,

    # functions
    deserialize_json_from_file,
    deserialize_json_from_string,
    flatten_stack,
    install_external_keepalive_monitor,
    instance_from_schema,
    register_serializable_object_type,
    register_upgrade_function,
    register_downgrade_function,
    set_type_record,
    _serialize_json_to_string,
    _serialize_json_to_file,
    type_version_map,
    release_to_schema_version_map,
)

from . _core_utils import ( # noqa
    add_method,
    _value_to_any,
    _add_mutable_mapping_methods,
    _add_mutable_sequence_methods,
)
from . import ( # noqa
    mediaReference,
    color,
    composition,
    composable,
    item,
)

__all__ = [
    'Color',
    'Composable',
    'Composition',
    'Item',
    'MediaReference',
    'SerializableObject',
    'SerializableObjectWithMetadata',
    'Track',
    'deserialize_json_from_file',
    'deserialize_json_from_string',
    'flatten_stack',
    'install_external_keepalive_monitor',
    'instance_from_schema',
    'set_type_record',
    'add_method',
    'upgrade_function_for',
    'downgrade_function_from',
    'serializable_field',
    'deprecated_field',
    'serialize_json_to_string',
    'serialize_json_to_file',
    'register_type',
    'type_version_map',
    'release_to_schema_version_map',
]


def serialize_json_to_string(root, schema_version_targets=None, indent=4):
    """Return an object, and everything it contains, as an OTIO JSON string.

    ``root`` is usually a :class:`~SerializableObject`, but it can be any value that
    OTIO can store in metadata, such as a dictionary or a ``RationalTime``.

    Use ``schema_version_targets`` to write older schema versions, so that the result
    can be read by an older version of OTIO.  The targets for each OTIO release are in
    :func:`~opentimelineio.core.release_to_schema_version_map`.  A ``ValueError`` is
    raised if a schema has no downgrade function for the version requested.

    Sample Code:

    .. code-block:: python

        import opentimelineio as otio

        clip = otio.schema.Clip(name="shot_010")
        text = otio.core.serialize_json_to_string(clip)
        print('"OTIO_SCHEMA": "Clip.2"' in text)    # True

        # Write version 1 of the Clip schema instead
        text = otio.core.serialize_json_to_string(clip, {"Clip": 1})
        print('"OTIO_SCHEMA": "Clip.1"' in text)    # True

        # Write everything on one line
        text = otio.core.serialize_json_to_string({"status": "final"}, indent=-1)
        print(text)                                 # {"status":"final"}

    :param SerializableObject root: The object to write.
    :param dict[str, int] schema_version_targets: Optional dictionary mapping schema
                                                  names to the versions to write.
                                                  Schemas that are not listed are
                                                  written at their current version.
    :param int indent: Number of spaces to indent each level.  A negative value writes
                       everything on one line.

    :returns: The JSON text.
    :rtype: str
    """
    return _serialize_json_to_string(
        _value_to_any(root),
        schema_version_targets or {},
        indent
    )


def serialize_json_to_file(
        root,
        filename,
        schema_version_targets=None,
        indent=4
):
    """Write an object, and everything it contains, to a file as OTIO JSON.

    This works like :func:`~opentimelineio.core.serialize_json_to_string`, but writes to
    a file.  An existing file is overwritten.  To write other file formats, use
    :func:`opentimelineio.adapters.write_to_file` instead.

    Sample Code:

    .. code-block:: python

        import opentimelineio as otio

        timeline = otio.schema.Timeline(name="my_edit")
        otio.core.serialize_json_to_file(timeline, "my_edit.otio")

        # Write a file that OTIO 0.14.0 can read
        releases = otio.core.release_to_schema_version_map()
        otio.core.serialize_json_to_file(
            timeline,
            "my_edit_v14.otio",
            schema_version_targets=releases["0.14.0"],
        )

    :param SerializableObject root: The object to write.
    :param str filename: Path of the file to write.
    :param dict[str, int] schema_version_targets: Optional dictionary mapping schema
                                                  names to the versions to write.
                                                  Schemas that are not listed are
                                                  written at their current version.
    :param int indent: Number of spaces to indent each level.  A negative value writes
                       everything on one line.

    :returns: ``True`` if the file was written.  A file that cannot be opened raises an
              ``OSError``.
    :rtype: bool
    """
    return _serialize_json_to_file(
        _value_to_any(root),
        filename,
        schema_version_targets or {},
        indent
    )


def register_type(classobj, schemaname=None):
    """Decorator that registers a subclass of :class:`~SerializableObject` as a schema.

    Once a class is registered, OTIO can create it when reading JSON.  Without this,
    the data is read as an ``UnknownSchema``.

    The class needs a ``_serializable_label``, which is the schema name and version
    separated by a period, for example ``"Shot.1"``.  Increase the version when the
    fields change, and see :func:`~opentimelineio.core.upgrade_function_for` for how to
    keep reading older files.

    Schema names must be unique.  If the name is already registered, the first class is
    kept and no error is raised.

    Sample Code:

    .. code-block:: python

        import opentimelineio as otio

        @otio.core.register_type
        class Shot(otio.core.SerializableObject):
            _serializable_label = "Shot.1"

            code = otio.core.serializable_field("code", required_type=str)

        shot = Shot()
        shot.code = "ABC_010"
        print(shot.schema_name(), shot.schema_version())    # Shot 1

        # Reading the JSON creates a Shot again
        text = otio.core.serialize_json_to_string(shot)
        restored = otio.core.deserialize_json_from_string(text)
        print(type(restored).__name__, restored.code)       # Shot ABC_010

    :param typing.Type[SerializableObject] classobj: The class to register.
    :param str schemaname: Schema name to use instead of the one in
                           ``_serializable_label``.  The version is then always 1.

    :returns: The same class.
    :rtype: typing.Type[SerializableObject]
    """
    label = classobj._serializable_label
    if schemaname is None:
        schema_name, schema_version = label.split(".", 2)
    else:
        schema_name, schema_version = schemaname, 1

    register_serializable_object_type(classobj, schema_name, int(schema_version))

    orig_init = classobj.__init__

    def __init__(self, *args, **kwargs):
        orig_init(self, *args, **kwargs)
        set_type_record(self, schema_name)

    classobj.__init__ = __init__
    return classobj


def upgrade_function_for(cls, version_to_upgrade_to):
    """Decorator that registers a function to upgrade data from an older schema.

    When OTIO reads data that is older than the registered schema version, it runs each
    upgrade function in order until the data is up to date.  For example, reading
    version 1 of a version 3 schema runs the upgrade to 2 and then the upgrade to 3.

    The function takes a dictionary of the older fields, and returns a new dictionary of
    the upgraded fields.  Only the fields that are returned are kept, so include the
    ones that did not change.  Do not modify and return the dictionary that was passed
    in, as its contents will be lost.

    An upgrade function is only needed when a field is renamed or its meaning changes.
    Adding or removing a field does not need one.

    Register the class with :func:`~opentimelineio.core.register_type` first.  Only one
    function can be registered for each version.  Any others are ignored.

    Sample Code:

    .. code-block:: python

        import opentimelineio as otio

        # Version 2 renamed the "shot_code" field to "code"
        @otio.core.register_type
        class Shot(otio.core.SerializableObject):
            _serializable_label = "Shot.2"

            code = otio.core.serializable_field("code", required_type=str)

        @otio.core.upgrade_function_for(Shot, 2)
        def upgrade_one_to_two(data):
            return {"code": data["shot_code"]}

        # Read version 1 data
        shot = otio.core.deserialize_json_from_string(
            '{"OTIO_SCHEMA": "Shot.1", "shot_code": "ABC_010"}'
        )
        print(shot.code)                # ABC_010
        print(shot.schema_version())    # 2

    :param typing.Type[SerializableObject] cls: The class to upgrade.
    :param int version_to_upgrade_to: The version that the function upgrades to.
    """

    def decorator_func(func):
        """ Decorator for marking upgrade functions """
        def wrapped_update(data):
            modified = func(data)
            data.clear()
            data.update(modified)

        register_upgrade_function(cls._serializable_label.split(".")[0],
                                  version_to_upgrade_to, wrapped_update)
        return func

    return decorator_func


def downgrade_function_from(cls, version_to_downgrade_from):
    """Decorator that registers a function to downgrade data to an older schema.

    Downgrade functions are used when an older version is asked for with the
    ``schema_version_targets`` argument of
    :func:`~opentimelineio.core.serialize_json_to_string` or
    :func:`~opentimelineio.core.serialize_json_to_file`.  Each one goes back a single
    version, so a function registered for version 5 downgrades from 5 to 4.

    The functions are run in order until the target version is reached.  Unlike upgrade
    functions, there can be no gaps: a ``ValueError`` is raised if one is missing.

    The function takes a dictionary of the newer fields, and returns a new dictionary of
    the older fields.  Only the fields that are returned are kept, so include the ones
    that did not change.  Do not modify and return the dictionary that was passed in, as
    its contents will be lost.

    Register the class with :func:`~opentimelineio.core.register_type` first.  Only one
    function can be registered for each version.  Any others are ignored.

    Sample Code:

    .. code-block:: python

        import opentimelineio as otio

        # Version 2 renamed the "shot_code" field to "code"
        @otio.core.register_type
        class Shot(otio.core.SerializableObject):
            _serializable_label = "Shot.2"

            code = otio.core.serializable_field("code", required_type=str)

        @otio.core.downgrade_function_from(Shot, 2)
        def downgrade_two_to_one(data):
            return {"shot_code": data["code"]}

        shot = Shot()
        shot.code = "ABC_010"

        # Write version 1 data
        text = otio.core.serialize_json_to_string(shot, {"Shot": 1}, indent=-1)
        print(text)     # {"OTIO_SCHEMA":"Shot.1","shot_code":"ABC_010"}

    :param typing.Type[SerializableObject] cls: The class to downgrade.
    :param int version_to_downgrade_from: The version that the function downgrades from.
                                          The result is one version lower.
    """

    def decorator_func(func):
        """ Decorator for marking downgrade functions """
        def wrapped_update(data):
            modified = func(data)
            data.clear()
            data.update(modified)

        register_downgrade_function(
            cls._serializable_label.split(".")[0],
            version_to_downgrade_from,
            wrapped_update
        )
        return func

    return decorator_func


def serializable_field(name, required_type=None, doc=None, default_value=None):
    """Create a property that is saved to JSON, for use in a subclass of
    :class:`~SerializableObject`.

    Use it in the body of a class registered with
    :func:`~opentimelineio.core.register_type`.  Values can be any type that OTIO can
    store in metadata, including other OTIO objects.

    If ``required_type`` is given, setting a value of another type raises a
    ``TypeError``.  ``None`` is always allowed.  The type is not checked when reading
    JSON.

    ``default_value`` is returned until the field is set.  It is not written to JSON.

    Sample Code:

    .. code-block:: python

        import opentimelineio as otio

        @otio.core.register_type
        class Shot(otio.core.SerializableObject):
            _serializable_label = "Shot.1"

            code = otio.core.serializable_field(
                "code", required_type=str, doc="The shot's code."
            )
            status = otio.core.serializable_field(
                "status", required_type=str, default_value="pending"
            )

        shot = Shot()
        shot.code = "ABC_010"
        print(shot.status)      # pending

        # Only fields that have been set are written
        text = otio.core.serialize_json_to_string(shot, indent=-1)
        print(text)             # {"OTIO_SCHEMA":"Shot.1","code":"ABC_010"}

        # The wrong type raises an error
        try:
            shot.code = 10
        except TypeError:
            print("code must be a string")

    :param str name: Name of the field in the JSON.  Usually the same as the attribute.
    :param type required_type: Type that values must have.  Any type is allowed by
                               default.
    :param str doc: Documentation for the property.
    :param Any default_value: Value to return if the field has not been set.

    :returns: The new property.
    :rtype: :py:class:`property`
    """

    def getter(self):
        return self._dynamic_fields.get(name, default_value)

    def setter(self, val):
        # always allow None values regardless of value of required_type
        if required_type is not None and val is not None:
            if not isinstance(val, required_type):
                raise TypeError(
                    "attribute '{}' must be an instance of '{}', not: {}".format(
                        name,
                        required_type,
                        type(val)
                    )
                )

        self._dynamic_fields[name] = val

    return property(getter, setter, doc=doc)


def deprecated_field():
    """Create a property that marks an attribute as deprecated, for use in a subclass of
    :class:`~SerializableObject`.

    Getting or setting the attribute raises a ``DeprecationWarning`` as an error, so
    code that still uses it stops with an exception.  Use it in place of a
    :func:`~opentimelineio.core.serializable_field` that should no longer be used.
    Objects that were saved with the old field can still be read.

    Sample Code:

    .. code-block:: python

        import opentimelineio as otio

        @otio.core.register_type
        class Shot(otio.core.SerializableObject):
            _serializable_label = "Shot.1"

            code = otio.core.serializable_field("code", required_type=str)
            shot_code = otio.core.deprecated_field()

        shot = Shot()
        try:
            shot.shot_code = "ABC_010"
        except DeprecationWarning:
            print("shot_code is deprecated, use code")

    :returns: The new property.
    :rtype: :py:class:`property`
    """

    def getter(self):
        raise DeprecationWarning

    def setter(self, val):
        raise DeprecationWarning

    return property(getter, setter, doc="Deprecated field, do not use.")
