<!-- Written by the framework's docs tool from its shared page physics2d.md: edit that page and write it again, not this file. -->

# 2D physics

> **Not in Unreal yet.** Box2D isn't there. A 2D game is Unreal's own: its 3D bodies held in a plane, by Project Settings > Physics > Default Degrees of Freedom or a Purr Body's Plane, and a character by its movement's Constrain to Plane, on the collision of Paper2D's sprites and tile maps.

A 2D game's match has a 2D physics of its own (the Box2D package): bodies that move in x and y and turn about z,
the same on every machine, rolled back and replayed with the match, and checked every tick. Bodies, colliders,
queries, touches, joints and layers are what they are in [3D physics](physics.md), with 2D's shapes: boxes, circles,
capsules, polygons and edges. This page says what 2D has of its own.

## Bodies and colliders

## One-way platforms

A one-way platform lets a body jump up through it from below and stands it on top. One that stops inside it falls
back through. What a touch was let through is part of the match, so a rollback in the middle of a jump plays it again
the same, and the platform moves and turns with its body.

## Joints

## Queries

## Layers

## Touches

## Hitting what a player saw

As in [3D](physics.md): keep a history of the bodies that can be shot, and cast the shot in the world as its owner saw
it. Bodies with no history stay solid, so a shot can't pass through walls.
