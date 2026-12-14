Dynamic bindings
================

A ``Tr2DynamicBinding`` copies a value from one object's attribute to another's every frame,
like a ``TriValueBinding``. The difference is that its source and destination are not object
references but paths, which are resolved against named roots supplied by the binding's owner.
This lets a template such as a :doc:`multi-effect <multieffect>` be authored before the objects
it binds exist.

The binding holds weak references to the resolved source and destination, so it does not keep
them alive.

Attributes
----------

- ``name``: Name of the binding.
- ``sourceObjectPath``, ``sourceObjectAttribute``: Path to the source object, and the attribute
  on it to read.
- ``destinationObjectPath``, ``destinationObjectAttribute``: Path to the destination object, and
  the attribute on it to write.
- ``scale``: Multiplier applied to the source value. Defaults to 1.
- ``bindingDelay``: Delay in milliseconds from linking until the binding starts copying.
- ``source``, ``destination``: Read-only. The resolved objects, or None.
- ``isSourceValid``, ``isDestinationValid``: Read-only. Whether each path resolved.
- ``binding``: Read-only. The underlying ``TriValueBinding``, or None when not linked.

The attributes are copied with the same rules as ``TriValueBinding``, including conversions such
as a float source to a vector destination, which writes the scaled value to every component.

Path syntax
-----------

A path starts with a root name and continues with any number of steps:

- ``.attr``: an object attribute of the current object. Only attributes are followed, not
  properties.
- ``[n]``: element ``n`` of a list. Negative indices count from the end.
- ``["name"]``: the element of a list whose ``name`` attribute is ``name``.

Examples, for a multi-effect with a parameter called ``ship``:

- ``ship``: the ship itself.
- ``ship.effectChildren[0]``: the ship's first effect child.
- ``ship.curveSets["Warp"]``: the ship's curve set called ``Warp``.
- ``Owner.curveSets[-1]``: the multi-effect's last curve set.

If any step fails, the path resolves to nothing and the binding stays unlinked; the matching
``isSourceValid`` or ``isDestinationValid`` is then False.

Linking and updating
--------------------

A binding links when its owner rebinds, and when one of its path, attribute or ``scale``
attributes is changed. Linking resolves both paths and, if both resolve, creates the value
binding. It does nothing until the binding has an owner.

Once linked, the binding copies its value every time the owner updates it, as soon as
``bindingDelay`` has passed. The delay counts from the first time the binding is linked; when
the simulation clock is rebased, the start time is moved with it.

Owners
------

Owners implement ``ITr2DynamicBindingOwner``, which supplies the root names. Current owners:

- ``EveMultiEffect`` (``bindings``): its parameters by name, its curve sets by name and
  ``Owner``. See :doc:`multieffect`.
- ``EveStretch3`` (``dynamicBindings``): its curve sets by name, ``Owner``, and
  ``SourceSpaceObject``, ``DestSpaceObject``, ``SourceObject``, ``DestObject``, ``MoveObject``
  and ``StretchObject``. Each of those exists only while the matching object is set.

Troubleshooting
---------------

- Check ``isSourceValid`` and ``isDestinationValid`` to find which path does not resolve.
- A path step that names a property rather than an attribute does not resolve.
- If the objects behind a root change without the owner noticing, call the owner's
  ``Rebind()`` to resolve the paths again.
