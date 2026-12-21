/* Original gfx1150 implementation of the same output pattern as the Metal probe. */
__attribute__((reqd_work_group_size(64, 1, 1)))
__kernel void pattern(__global unsigned *out)
{
    unsigned i = __builtin_amdgcn_workgroup_id_x() * 64u + __builtin_amdgcn_workitem_id_x();
    if (i < 256u)
        out[i] = (0x13579bdfu ^ (i * 2654435761u)) + i;
}
