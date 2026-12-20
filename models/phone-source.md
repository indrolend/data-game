# DATA phone material provenance

Source: locally retained authored DATA_phone_release.glb, SHA-256
998ae2839049bc0b41540323100cb6d35ab487a9038f854e09c22a5fb624d5d8.
The source is present in the historical digital-breakdown-apk/native-models/source
directory. The recovery checkpoint f8cfad63 contains the DBM2 geometry.

DBM3 preserves all positions, authored normals and UV data byte-for-byte.
Seven batches retain the six GLB materials (the two controls share one).
Each 24-byte DBM2 material batch is followed by metallic, roughness and
three emissive factors, as five little-endian float32 values.
The native renderer approximates these with existing compatibility
lighting. No new render pass or texture is required.

Reproduce with tools/restore-dbmesh-materials.py using the source GLB and
checkpoint DBM2 as inputs.
