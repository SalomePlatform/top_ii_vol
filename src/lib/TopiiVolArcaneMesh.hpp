/*****************************************************************************

             This file is a part of top-ii-vol meshing tools.

     -------------------------------------------------------------------

     Author(s): Mohd Afeef Badri
     Email    : mohd-afeef.badri@hotmail.com
     Date     : 2026‑12‑21

     -------------------------------------------------------------------

     top-ii-vol  provides  sequential  and  parallel tools for  creating
     volumic tetrahedral meshes from a topology defined by a point cloud.
     top-ii-vol  is  distributed in the hope that it will be useful, but
     WITHOUT  ANY  WARRANTY; or  without  even  the  implied warranty of
     MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

*******************************************************************************/

namespace topiivol
{
using namespace std;

struct CellRange
{
    int begin;
    int end;
};

inline CellRange splitCells(int cells, int parts, int part)
{
    const int base = cells / parts;
    const int extra = cells % parts;
    const int begin = part * base + min(part, extra);
    return {begin, begin + base + (part < extra)};
}

struct BoundarySurface
{
    const char* name;
    int axis;
    bool last;
};

inline void arcaneMeshError(int rank, const string& message)
{
    cout << "ERROR! Rank " << rank << ": " << message << endl;
    MPI_Abort(MPI_COMM_WORLD, 111);
    exit(111);
}

inline long long nodeTag(const array<int, 3>& points, int x, int y, int z)
{
    return (static_cast<long long>(y) * points[0] + x) * points[2] + z + 1;
}

inline long long firstTetraTag(const array<int, 3>& points, int x, int y, int z)
{
    return 6 * ((static_cast<long long>(y) * (points[0] - 1) + x) * (points[2] - 1) + z) + 1;
}

inline double heightAt(double top, double depth, int layer, int layers)
{
    return layer == layers - 1 ? depth : top + (depth - top) * (double(layer) / (layers - 1));
}

inline void writeEntity(ofstream& mesh, const array<double, 3>& lower, const array<double, 3>& upper,
                        int tag, int physical_tag)
{
    mesh << tag << ' ' << lower[0] << ' ' << lower[1] << ' ' << lower[2] << ' '
         << upper[0] << ' ' << upper[1] << ' ' << upper[2] << " 1 " << physical_tag << " 0\n";
}

inline void writeTriangle(ofstream& mesh, long long tag, long long a, long long b, long long c)
{
    mesh << tag << ' ' << a << ' ' << b << ' ' << c << '\n';
}

//-----------------------------------------------------------------------------------//
//---- Writing the partition in MSH 4.1 format -----
//-----------------------------------------------------------------------------------//

inline void writeArcaneMesh(const string& input, const string& path,
                           const array<int, 3>& points, const array<int, 3>& partitions,
                           double depth, int rank, int size)
{
    //-----------------------------------------------------------------------------------//
    //---- Checking grid and partition dimensions -----
    //-----------------------------------------------------------------------------------//

    int remaining = size;
    for (int axis = 0; axis < 3; ++axis)
    {
        const int parts = partitions[axis];
        if (points[axis] < 2 || parts < 1 || parts >= points[axis] || remaining % parts != 0)
            arcaneMeshError(rank, "Need at least one grid cell per partition and axis, with one partition per MPI rank");
        remaining /= parts;
    }
    if (remaining != 1)
        arcaneMeshError(rank, "Partition counts must multiply to the number of MPI ranks");

    // A grid cell produces six tetrahedra and at most twelve exterior triangles.
    if (static_cast<long long>(points[0]) * points[1] > LLONG_MAX / 18 / points[2])
        arcaneMeshError(rank, "Grid is too large for 64-bit MSH tags");

    //-----------------------------------------------------------------------------------//
    //---- Divisions in X, Y and Z -----
    //-----------------------------------------------------------------------------------//

    // Ranks vary fastest in X. Neighboring ranges share their endpoint nodes.
    const array<int, 3> part = {{rank % partitions[0], rank / partitions[0] % partitions[1],
                             rank / partitions[0] / partitions[1]}};
    array<CellRange, 3> range;
    array<int, 3> cells;
    for (int axis = 0; axis < 3; ++axis)
    {
        range[axis] = splitCells(points[axis] - 1, partitions[axis], part[axis]);
        cells[axis] = range[axis].end - range[axis].begin;
    }

    //-----------------------------------------------------------------------------------//
    //---- Reading the point cloud -----
    //-----------------------------------------------------------------------------------//

    ifstream cloud(input);
    if (!cloud)
        arcaneMeshError(rank, "Cannot open point cloud " + input);
    vector<array<double, 3>> local_surface;
    local_surface.reserve(static_cast<long long>(cells[0] + 1) * (cells[1] + 1));
    array<double, 3> lower = {{HUGE_VAL, HUGE_VAL, HUGE_VAL}};
    array<double, 3> upper = {{-HUGE_VAL, -HUGE_VAL, -HUGE_VAL}};
    array<array<double, 3>, 3> grid_basis = {};
    for (int y = 0; y <= range[1].end; ++y)
    {
        for (int x = 0; x < points[0]; ++x)
        {
            array<double, 3> point;
            if (!(cloud >> point[0] >> point[1] >> point[2]) ||
                !isfinite(point[0]) || !isfinite(point[1]) || !isfinite(point[2]))
                arcaneMeshError(rank, "Invalid XYZ point in " + input + " at row " + to_string(y + 1) +
                                ", column " + to_string(x + 1));
            if (y == 0 && x < 2)
                grid_basis[x] = point;
            if (y == 1 && x == 0)
                grid_basis[2] = point;
            if (y < range[1].begin || x < range[0].begin || x > range[0].end)
                continue;
            if (!isfinite(depth) || depth >= point[2])
                arcaneMeshError(rank, "Mesh depth must be finite and below the terrain");
            local_surface.push_back(point);
            for (int axis = 0; axis < 2; ++axis)
            {
                lower[axis] = min(lower[axis], point[axis]);
                upper[axis] = max(upper[axis], point[axis]);
            }
            lower[2] = min(lower[2], heightAt(point[2], depth, range[2].end, points[2]));
            upper[2] = max(upper[2], heightAt(point[2], depth, range[2].begin, points[2]));
        }
    }

    // Row order can reverse the grid orientation, as in the bundled DEM.
    const array<double, 3>& origin = grid_basis[0];
    const array<double, 3>& along_x = grid_basis[1];
    const array<double, 3>& along_y = grid_basis[2];
    const double area = (along_x[0] - origin[0]) * (along_y[1] - origin[1]) -
                        (along_x[1] - origin[1]) * (along_y[0] - origin[0]);
    if (!isfinite(area) || area == 0)
        arcaneMeshError(rank, "Point cloud starts with a degenerate horizontal grid cell");
    const bool reverse_winding = area < 0;

    //-----------------------------------------------------------------------------------//
    //---- Counting elements and numbering boundary triangles -----
    //-----------------------------------------------------------------------------------//

    const array<BoundarySurface, 6> surfaces = {{
        {"left", 0, false}, {"front", 1, false}, {"top", 2, false},
        {"right", 0, true}, {"back", 1, true}, {"bottom", 2, true}
    }};
    array<long long, 6> face_counts = {};
    const long long tetrahedra = 6 * static_cast<long long>(cells[0]) * cells[1] * cells[2];
    long long triangle_count = 0;
    for (size_t i = 0; i < surfaces.size(); ++i)
    {
        const BoundarySurface& surface = surfaces[i];
        const int axis = surface.axis;
        const int boundary_part = surface.last ? partitions[axis] - 1 : 0;
        if (part[axis] == boundary_part)
        {
            face_counts[i] = 2 * static_cast<long long>(cells[(axis + 1) % 3]) * cells[(axis + 2) % 3];
            triangle_count += face_counts[i];
        }
    }
    // Number the volume cells first so Arcane sees a dense range of cell tags.
    const long long global_tetrahedra = 6 * static_cast<long long>(points[0] - 1) * (points[1] - 1) * (points[2] - 1);
    long long triangle_offset = 0;
    MPI_Exscan(&triangle_count, &triangle_offset, 1, MPI_LONG_LONG_INT, MPI_SUM, MPI_COMM_WORLD);
    if (rank == 0)
        triangle_offset = 0;
    const long long first_triangle = global_tetrahedra + triangle_offset + 1;

    //-----------------------------------------------------------------------------------//
    //---- Header for msh4.1 -----
    //-----------------------------------------------------------------------------------//

    ofstream mesh(path);
    if (!mesh)
        arcaneMeshError(rank, "Cannot open mesh output " + path);
    // Write enough digits to read back the same double-precision coordinates.
    mesh << setprecision(17);
    mesh << "$MeshFormat\n4.1 0 8\n$EndMeshFormat\n";
    mesh << "$PhysicalNames\n7\n";
    for (size_t i = 0; i < surfaces.size(); ++i)
        mesh << "2 " << i + 1 << " \"" << surfaces[i].name << "\"\n";
    mesh << "3 7 \"volume\"\n$EndPhysicalNames\n";
    mesh << "$Entities\n0 0 6 1\n";
    for (int i = 1; i <= 6; ++i)
        writeEntity(mesh, lower, upper, i, i);
    writeEntity(mesh, lower, upper, 1, 7);
    mesh << "$EndEntities\n";

    //-----------------------------------------------------------------------------------//
    //---- Generating points -----
    //-----------------------------------------------------------------------------------//

    const long long node_count = static_cast<long long>(cells[0] + 1) * (cells[1] + 1) * (cells[2] + 1);
    mesh << "$Nodes\n1 " << node_count << ' '
         << nodeTag(points, range[0].begin, range[1].begin, range[2].begin) << ' '
         << nodeTag(points, range[0].end, range[1].end, range[2].end) << "\n3 1 0 " << node_count << '\n';
    for (int y = range[1].begin; y <= range[1].end; ++y)
        for (int x = range[0].begin; x <= range[0].end; ++x)
            for (int z = range[2].begin; z <= range[2].end; ++z)
                mesh << nodeTag(points, x, y, z) << '\n';
    for (const array<double, 3>& point : local_surface)
        for (int z = range[2].begin; z <= range[2].end; ++z)
            mesh << point[0] << ' ' << point[1] << ' ' << heightAt(point[2], depth, z, points[2]) << '\n';
    mesh << "$EndNodes\n";

    //-----------------------------------------------------------------------------------//
    //---- Generating boundary triangles -----
    //-----------------------------------------------------------------------------------//

    const long long first_tetra = firstTetraTag(points, range[0].begin, range[1].begin, range[2].begin);
    const long long last_element = triangle_count > 0 ? first_triangle + triangle_count - 1 :
        firstTetraTag(points, range[0].end - 1, range[1].end - 1, range[2].end - 1) + 5;
    mesh << "$Elements\n" << surfaces.size() + 1 << ' ' << tetrahedra + triangle_count << ' '
         << first_tetra << ' ' << last_element << '\n';
    long long triangle_tag = first_triangle;
    for (size_t i = 0; i < surfaces.size(); ++i)
    {
        // Arcane creates the face group from its block, even on an empty rank.
        mesh << "2 " << i + 1 << " 2 " << face_counts[i] << '\n';
        if (face_counts[i] == 0)
            continue;
        const BoundarySurface& surface = surfaces[i];
        const int axis = surface.axis;
        const int u = (axis + 1) % 3;
        const int v = (axis + 2) % 3;
        array<int, 3> corner;
        corner[axis] = surface.last ? range[axis].end : range[axis].begin;
        for (int j = range[v].begin; j < range[v].end; ++j)
        {
            for (int k = range[u].begin; k < range[u].end; ++k)
            {
                corner[u] = k;
                corner[v] = j;
                const long long a = nodeTag(points, corner[0], corner[1], corner[2]);
                ++corner[u];
                long long b = nodeTag(points, corner[0], corner[1], corner[2]);
                ++corner[v];
                const long long d = nodeTag(points, corner[0], corner[1], corner[2]);
                --corner[u];
                long long c = nodeTag(points, corner[0], corner[1], corner[2]);
                if (surface.last != reverse_winding)
                    swap(b, c);
                // Match the face diagonals of the six-tetrahedron cell split.
                if (axis == 2)
                {
                    writeTriangle(mesh, triangle_tag++, a, b, d);
                    writeTriangle(mesh, triangle_tag++, a, d, c);
                }
                else
                {
                    writeTriangle(mesh, triangle_tag++, a, b, c);
                    writeTriangle(mesh, triangle_tag++, b, d, c);
                }
            }
        }
    }

    //-----------------------------------------------------------------------------------//
    //---- Generating tetrahedra -----
    //-----------------------------------------------------------------------------------//

    mesh << "3 1 4 " << tetrahedra << '\n';
    // The six tetrahedra meet along cube diagonal 1--6.
    const int tetra_nodes[6][4] = {
        {1, 6, 0, 2}, {1, 6, 2, 3}, {1, 6, 3, 7},
        {1, 6, 7, 5}, {1, 6, 5, 4}, {1, 6, 4, 0}
    };
    const int first_node = reverse_winding ? 1 : 0;
    const int second_node = 1 - first_node;
    for (int y = range[1].begin; y < range[1].end; ++y)
    {
        for (int x = range[0].begin; x < range[0].end; ++x)
        {
            for (int z = range[2].begin; z < range[2].end; ++z)
            {
                const long long corners[8] = {
                    nodeTag(points, x, y, z), nodeTag(points, x, y, z + 1),
                    nodeTag(points, x + 1, y, z), nodeTag(points, x + 1, y, z + 1),
                    nodeTag(points, x, y + 1, z), nodeTag(points, x, y + 1, z + 1),
                    nodeTag(points, x + 1, y + 1, z), nodeTag(points, x + 1, y + 1, z + 1)
                };
                long long tetra_tag = firstTetraTag(points, x, y, z);
                for (const int (&tetra)[4] : tetra_nodes)
                    mesh << tetra_tag++ << ' ' << corners[tetra[first_node]]
                         << ' ' << corners[tetra[second_node]]
                         << ' ' << corners[tetra[2]] << ' ' << corners[tetra[3]] << '\n';
            }
        }
    }
    mesh << "$EndElements\n";
    mesh.close();
    if (!mesh)
        arcaneMeshError(rank, "Failed writing mesh output " + path);
}
}
