Multi-effects
=============

An ``EveMultiEffect`` is a reusable effect template that ties several scene objects together,
for example a ship and an effect root, and drives them. It renders nothing itself: it is added
to the scene so that it is updated every frame, and it changes the objects it is given through
dynamic bindings, curve sets and controllers.

A multi-effect is typically authored as a ``.red`` file with named, empty parameters. At runtime
script loads it, assigns the objects to the parameters and adds it to the scene.

Attributes
----------

- ``name``: Name of the multi-effect.
- ``parameters``: List of ``EveMultiEffectParameter``; named slots that script fills with objects.
- ``bindings``: List of ``Tr2DynamicBinding``; value bindings between the parameters, curve sets
  and the multi-effect itself. See :doc:`dynamic-bindings`.
- ``curveSets``: List of ``TriCurveSet``; animation that runs on the multi-effect.
- ``controllers``: List of controllers that control the multi-effect.
- ``externalParameters``: List of ``Tr2ExternalParameter``. These are exposed to Python so script
  can set values in the multi-effect's object tree (for example a curve value or a binding's
  ``scale``) by name, as settings or as targets for other bindings.

Parameters
----------

An ``EveMultiEffectParameter`` has:

- ``name``: The name bindings and controllers use to refer to the parameter. Persisted.
- ``object``: The object assigned to the parameter. Not persisted; it is set at runtime.
- ``type``: The kind of object the parameter expects: ``EveSpaceObject2``, ``EveEffectRoot2``,
  ``Anything`` or ``Undefined`` (the default). It only affects ``isValid``; any object can be
  assigned.
- ``isValid``: Read-only. True when ``object`` is set and matches ``type``. With type
  ``Undefined`` it is always false.

Assign objects with ``SetParameter(name, object)``, which returns False if no parameter has that
name, or by setting ``object`` on the parameter directly. Both rebind the multi-effect, so the
bindings pick up the new object straight away.

Binding roots
-------------

Paths in the multi-effect's dynamic bindings start from one of these names:

- the ``name`` of each parameter, which resolves to its ``object``;
- the ``name`` of each curve set;
- ``Owner``, the multi-effect itself.

Controllers see the parameters by name as well, through ``GetBindingRoots``.

Curve sets
----------

All curve sets are updated every frame with the scene time. They are played and stopped by name
through the curve set owner interface: ``PlayCurveSet(name, rangeName)`` plays the curve set, or
only the named time range when ``rangeName`` is given, and ``StopCurveSet(name)`` stops it.
``GetCurveSetDuration`` and ``GetRangeDuration`` return the longest duration among the curve
sets with that name.

Controllers
-----------

Controllers are linked to the multi-effect when they are added and on every full rebind. Use
``SetControllerVariable(name, value)``, ``HandleControllerEvent(name)`` and
``StartControllers()`` to drive them; each call is passed on to every controller.

The multi-effect updates its controllers with a fixed ``normalizedUpdateFrequency`` of ``0.5``.
For a throttled controller this means it always runs halfway between its minimum and maximum
update frequency; the multi-effect does not change the rate with distance.

Lifecycle and rebinding
-----------------------

- ``Initialize`` sets the multi-effect as owner of its parameters and bindings, then rebinds.
- Adding or removing parameters, bindings or controllers triggers a full rebind.
- ``Rebind(onlyUpdateBindings=False)`` re-links every binding and copies its value once. With
  ``onlyUpdateBindings=False`` it also re-links the controllers.

Each frame the multi-effect updates, in order: curve sets, then controllers, then bindings. A
binding therefore copies the curve values of the same frame.

Python example
--------------

A multi-effect that scales an effect root to the size of a ship. The parameter objects would
normally come from the scene; the binding's ``scale`` is exposed as an external parameter so
script can tune it. In practice the multi-effect, its parameters, binding and external parameter
are authored in a ``.red`` file and only the ``SetParameter`` calls are made at runtime.

.. code-block:: python

    import trinity

    multiEffect = trinity.EveMultiEffect()
    multiEffect.name = "ShipAura"

    for name in ("ship", "aura"):
        parameter = trinity.EveMultiEffectParameter()
        parameter.name = name
        multiEffect.parameters.append(parameter)

    # aura.scaling = ship.boundingSphereRadius * scale
    binding = trinity.Tr2DynamicBinding()
    binding.name = "SizeToShip"
    binding.sourceObjectPath = "ship"
    binding.sourceObjectAttribute = "boundingSphereRadius"
    binding.destinationObjectPath = "aura"
    binding.destinationObjectAttribute = "scaling"
    binding.scale = 1.5
    multiEffect.bindings.append(binding)

    sizeFactor = trinity.Tr2ExternalParameter()
    sizeFactor.name = "SizeFactor"
    sizeFactor.destinationObject = binding
    sizeFactor.destinationAttribute = "scale"
    multiEffect.externalParameters.append(sizeFactor)

    # At runtime: fill the parameters and add the multi-effect to the scene.
    multiEffect.SetParameter("ship", ship)          # an EveSpaceObject2
    multiEffect.SetParameter("aura", auraEffect)    # an EveEffectRoot2
    scene.objects.append(multiEffect)

    assert binding.isSourceValid and binding.isDestinationValid

    # Later, tune the effect from script.
    sizeFactor.SetValue(2.0)
