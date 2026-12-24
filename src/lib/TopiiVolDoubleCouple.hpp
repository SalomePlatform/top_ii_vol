/*****************************************************************************

             This file is a part of top-ii-vol meshing tools.

     -------------------------------------------------------------------

     Author(s): Mohd Afeef Badri
     Email    : mohd-afeef.badri@hotmail.com
     Date     : 2026‑12‑22

     -------------------------------------------------------------------

     top-ii-vol  provides  sequential  and  parallel tools for  creating
     volumic tetrahedral meshes from a topology defined by a point cloud.
     top-ii-vol  is  distributed in the hope that it will be useful, but
     WITHOUT  ANY  WARRANTY; or  without  even  the  implied warranty of
     MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

*******************************************************************************/

namespace topiivol
{

const int dc_count = 4;
const int dc_first_tag = 101;
const double dc_tolerance = 5e-7; // Todo: Make this a CLI option
const char* const dc_names[dc_count] = {"dcNorth", "dcSouth", "dcEast", "dcWest"};

struct DoubleCouplePoint
{
    long long node;
    double distance;
    double xyz[3];
};

inline bool finiteCoordinate(double value)
{
    const double limit = std::numeric_limits<double>::max();
    return value >= -limit && value <= limit;
}

inline bool readDoubleCoupleCenter(int argc, char** argv, int option, double center[3])
{
    if (argc - option <= 3)
        return false;

    for (int i = 0; i < 3; i++)
    {
        const char* value = argv[option + i + 1];
        char* end;
        center[i] = std::strtod(value, &end);
        if (end == value || *end != '\0' || !finiteCoordinate(center[i]))
            return false;
    }
    return true;
}

inline void findDoubleCouplePoints(DoubleCouplePoint points[dc_count], const double center[3],
                                   const double xyz[3], long long node)
{
    const int axis[dc_count] = {2, 2, 0, 0};
    const int sign[dc_count] = {1, -1, -1, 1};
    const double delta[3] = {xyz[0] - center[0], xyz[1] - center[1], xyz[2] - center[2]};

    for (int i = 0; i < dc_count; i++)
    {
        int a = axis[i];
        double distance = sign[i] * delta[a];
        double across1 = delta[(a + 1) % 3];
        double across2 = delta[(a + 2) % 3];
        if (across1 >= -dc_tolerance && across1 <= dc_tolerance &&
            across2 >= -dc_tolerance && across2 <= dc_tolerance && distance > dc_tolerance &&
            (points[i].node == 0 || distance < points[i].distance ||
             (distance == points[i].distance && node < points[i].node)))
        {
            points[i].node = node;
            points[i].distance = distance;
            for (int j = 0; j < 3; j++)
                points[i].xyz[j] = xyz[j];
        }
    }
}

inline bool missingDoubleCouplePoints(const long long nodes[dc_count])
{
    for (int i = 0; i < dc_count; i++)
        if (nodes[i] == 0)
            return true;
    return false;
}

inline bool isDoubleCouplePoint(const DoubleCouplePoint points[dc_count], long long node)
{
    for (int i = 0; i < dc_count; i++)
        if (points[i].node == node)
            return true;
    return false;
}

inline bool insideTerrainTriangle(const double center[3], double depth,
                                  const double a[3], const double b[3], const double c[3])
{
    double bx = b[0] - a[0], by = b[1] - a[1];
    double cx = c[0] - a[0], cy = c[1] - a[1];
    double x = center[0] - a[0], y = center[1] - a[1];
    double area = bx * cy - by * cx;
    if (area == 0)
        return false;
    double v = (x * cy - y * cx) / area;
    double w = (bx * y - by * x) / area;
    const double roundoff = 32 * std::numeric_limits<double>::epsilon();
    if (v < -roundoff || w < -roundoff || v + w > 1 + roundoff)
        return false;

    double top = a[2] + v * (b[2] - a[2]) + w * (c[2] - a[2]);
    return (center[2] >= depth && center[2] <= top) ||
           (center[2] <= depth && center[2] >= top);
}

inline bool insideTerrainCell(const double center[3], double depth, const double a[3],
                              const double b[3], const double c[3], const double d[3])
{
    return insideTerrainTriangle(center, depth, a, b, d) ||
           insideTerrainTriangle(center, depth, a, d, c);
}

inline void nearestHypocenter(DoubleCouplePoint& nearest, const double center[3],
                              const double xyz[3], long long node)
{
    double dx = xyz[0] - center[0], dy = xyz[1] - center[1], dz = xyz[2] - center[2];
    double distance = dx * dx + dy * dy + dz * dz;
    if (nearest.node == 0 || distance < nearest.distance ||
        (distance == nearest.distance && node < nearest.node))
    {
        nearest.node = node;
        nearest.distance = distance;
        for (int i = 0; i < 3; i++)
            nearest.xyz[i] = xyz[i];
    }
}

inline void hypocenterNeighbors(long long node, int layers, bool increasing_x, bool descending_z,
                                long long nodes[dc_count])
{
    int west = increasing_x ? layers : -layers;
    int north = descending_z ? -1 : 1;
    nodes[0] = node + north;
    nodes[1] = node - north;
    nodes[2] = node - west;
    nodes[3] = node + west;
}

inline bool validHypocenterNeighbors(const double center[3], double north, double south,
                                     double east, double west)
{
    return south < center[2] && center[2] < north && east < center[0] && center[0] < west;
}

inline void printHypocenter(long long node, const double xyz[3])
{
    std::printf("   Snapped hypocenter :: node %lld at (%.15g, %.15g, %.15g)\n",
                node, xyz[0], xyz[1], xyz[2]);
    std::fflush(stdout);
}

}
