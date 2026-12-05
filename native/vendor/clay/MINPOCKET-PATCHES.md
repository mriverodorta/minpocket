# Local Clay adaptations

MinPocket retains Clay's upstream license. The shared SDK owns its single implementation.

- Persistent scroll/clipping storage scales with twice the configured element budget,
  replacing upstream's fixed ten-container allocation. Declarative trees can contain
  more than ten clipped components. Memory sizing uses the same allocation path.
- The document host calls `Clay_UpdateScrollContainers` before each layout to reclaim
  obsolete clipping records. The doubled budget covers replacement-frame overlap.

The SDK document and scene tests exercise nested clipping, repeated collections,
replacement layouts, independent contexts and rotated canvas guards.
