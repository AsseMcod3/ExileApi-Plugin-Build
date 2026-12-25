#ifndef RR_WORLD_MESH_H
#define RR_WORLD_MESH_H
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {const char* name;unsigned vertices,triangles;const float* position;const unsigned short* indices;float low[3],high[3];} RR_WORLD_MESH;
/* One immutable original-asset pack, loaded by the background reader only. */
int rr_wm_initialize(void);
int rr_wm_find(const char* name);
int rr_wm_get(int index,RR_WORLD_MESH* out);
#ifdef __cplusplus
}
#endif
#endif
