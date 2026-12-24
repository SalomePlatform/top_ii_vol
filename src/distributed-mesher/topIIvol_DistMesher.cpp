/*****************************************************************************

             This file is a part of top-ii-vol meshing tools.

     -------------------------------------------------------------------

     Author(s): Mohd Afeef Badri
     Email    : mohd-afeef.badri@hotmail.com
     Date     : 2019‑10‑29

     -------------------------------------------------------------------

     top-ii-vol  provides  sequential  and  parallel tools for  creating
     volumic tetrahedral meshes from a topology defined by apoint cloud.
     top-ii-vol  is  distributed in the hope that it will be useful, but
     WITHOUT  ANY  WARRANTY; or  without  even  the  implied warranty of
     MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

*******************************************************************************/


#include <iostream>
#include <fstream>
#include <string>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <iomanip>
#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <limits>
#include <vector>
#include <mpi.h>

#include "../lib/TopiiVolArcaneMesh.hpp"

using namespace std;

int main(int argc, char **argv)
{

//-----------------------------------------------------------------------------------//
//---- MPI variables -----
//-----------------------------------------------------------------------------------//

    int mpisize;
    int mpirank;

    MPI_Init(&argc, &argv);
    MPI_Comm_size(MPI_COMM_WORLD, &mpisize);
    MPI_Comm_rank(MPI_COMM_WORLD, &mpirank);

//-----------------------------------------------------------------------------------//
//---- Logo -----
//-----------------------------------------------------------------------------------//

    if(mpirank==0)
      #include "./../lib/LogoTopiiVolCpp.hpp"

//-----------------------------------------------------------------------------------//
//---- I/O Files -----
//-----------------------------------------------------------------------------------//

    string *inputfile  = new string();
    string *outputfile = new string();
    string *meshtype = new string();

    *inputfile  = "./../../data/DEM_160m.xyz";
    *outputfile = "point-cloud-strip";
    *meshtype = "mesh";

//-----------------------------------------------------------------------------------//
//---- Input Parameters -----
//-----------------------------------------------------------------------------------//

    string *time_log  = new string();
    *time_log  = "";

//-----------------------------------------------------------------------------------//
//---- Input Parameters -----
//-----------------------------------------------------------------------------------//


//-----------------------------------------//
//---- Points in z and zmax -----
//-----------------------------------------//

    double zmax = -1920.0  ;
    int    pntz = 9        ;

//-----------------------------------------//
//---- Points in x & y on the surface -----
//-----------------------------------------//

    // 10m  20m  40m  80m 160m
    int pntx = 32; // 500; 250; 125; 63; 32;
    int pnty = 29; // 451; 226; 113; 57; 29;

//-----------------------------------------//
//---- Partitions in x and y -----
//-----------------------------------------//

    int NpX = mpisize;
    int NpY = 1;
    int NpZ = 1;

    const char* output_path = nullptr;
    bool userpartitioning = false;       
    bool has_double_couple = false;
    double center[3];

//-----------------------------------------------------------------------------------//
//---- Comandline Parameters -----
//-----------------------------------------------------------------------------------//

    for(int i=1; i<argc; i++)
        {
            if (!strcmp(argv[i], "--double-couple"))
            {
                if (!topiivol::readDoubleCoupleCenter(argc, argv, i, center))
                {
                    if (mpirank == 0)
                        cerr << "--double-couple requires three finite coordinates: X Y Z\n";
                    MPI_Finalize();
                    return 1;
                }
                has_double_couple = true;
                i += 3;
                continue;
            }
            if (i + 1 == argc)
                break;

            if(!strcmp(argv[i], "--xpoints"))
                pntx = atoi(argv[i+1]);

            if(!strcmp(argv[i], "--ypoints"))
                pnty = atoi(argv[i+1]);

            if(!strcmp(argv[i], "--zpoints"))
                pntz = atoi(argv[i+1]);

            if(!strcmp(argv[i], "--partition_x"))
            {   NpX = atoi(argv[i+1]); 
                userpartitioning = true;
            }

            if(!strcmp(argv[i], "--partition_y"))
            {   NpY = atoi(argv[i+1]);
                userpartitioning = true;
            }                

            if(!strcmp(argv[i], "--partition_z"))
            {   NpZ = atoi(argv[i+1]);
                userpartitioning = true;
            }                                                

            if(!strcmp(argv[i], "--depth"))
                zmax = std::strtod(argv[i+1], nullptr);

            if(!strcmp(argv[i], "--in"))
                *inputfile = argv[i+1];

            if(!strcmp(argv[i], "--out"))
                output_path = argv[i+1];

            if(!strcmp(argv[i], "--format"))
                *meshtype = argv[i+1];
                
        }

    const bool uses_arcane_writer = *meshtype == "arcane" || *meshtype == "msh4" || *meshtype == "msh41";
    if (has_double_couple && !uses_arcane_writer)
    {
        if (mpirank == 0)
            cerr << "--double-couple requires --format arcane, msh4 or msh41\n";
        MPI_Finalize();
        return 1;
    }

//-----------------------------------------------------------------------------------//
//---- Automatic partitioning for no userpartioning -----
//-----------------------------------------------------------------------------------//

    if(!userpartitioning)
    {
      if(pnty>=pntx && pnty>=pntz)
      {
        NpX = 1; NpY = mpisize; NpZ = 1;           
      }
      else if(pntx>pnty && pntx>=pntz)
      {
        NpX = mpisize; NpY = 1; NpZ = 1;     
      }
      else if(pntz>pnty && pntz>pntx)
      {
        NpX = 1; NpY = 1; NpZ = mpisize;     
      }
    }   
    
    if (uses_arcane_writer)
    {
        double started = MPI_Wtime();
        const char* output = output_path ? output_path :
                             (*meshtype == "arcane" ? "." : outputfile->c_str());
        string mesh_path;
        if (*meshtype == "arcane")
        {
            char rank_file[32];
            std::snprintf(rank_file, sizeof(rank_file), "CPU%05d.msh", mpirank);
            mesh_path = string(output) + "/" + rank_file;
        }
        else
        {
            mesh_path = string(output) + "_" + std::to_string(mpirank) + ".msh";
        }
        if (mpirank == 0)
        {
            cout << " *============================================================*\n"
                 << "   Mesh format    :: " << *meshtype << " (Gmsh 4.1)\n"
                 << "   Grid points    :: " << pntx << " x " << pnty << " x " << pntz << '\n'
                 << "   MPI partitions :: " << NpX << " x " << NpY << " x " << NpZ << '\n'
                 << "   Z depth        :: " << zmax << '\n'
                 << "   Input file     :: " << *inputfile << '\n'
                 << "   Output files   :: " << output
                 << (*meshtype == "arcane" ? "/CPU%05d.msh" : "_<rank>.msh") << '\n'
                 << " *============================================================*" << endl;
        }
        try
        {
            bool written = topiivol::writeArcaneMesh(*inputfile, mesh_path,
                            {{pntx, pnty, pntz}}, {{NpX, NpY, NpZ}}, zmax, mpirank, mpisize,
                            has_double_couple ? center : NULL);
            if (written)
            {
                MPI_Barrier(MPI_COMM_WORLD);
                if (mpirank == 0)
                    cout << "   Mesh generation finished in " << MPI_Wtime() - started << " s" << endl;
            }
            MPI_Finalize();
            return written ? 0 : 1;
        }
        catch (const std::exception& e)
        {
            cerr << "Rank " << mpirank << ": " << e.what() << endl;
            MPI_Abort(MPI_COMM_WORLD, 1);
            return 1;
        }
    }

//-----------------------------------------------------------------------------------//
//---- Time variable -----
//-----------------------------------------------------------------------------------//

    double t1 = 0     ,
           t_phase    ;    

//-----------------------------------------------------------------------------------//
//---- Main algo for partitioning -----
//-----------------------------------------------------------------------------------//

   t_phase = MPI_Wtime();
   {                                                   // Temporary solution
    #include "./../lib/TopiiVolParPartAlgo1D2D3D.hpp"  // Temporary solution
   }                                                   // Temporary solution
   
//    if(mpirank==0)                                          // Algorithm  fails  for 
//        {                                                   // more than 508 domains
//            #include "./../lib/TopiiVolPartAlgo1D2D3D.hpp"  // due to limitation  on
//        }                                                   // parallel file streams
    t_phase = MPI_Wtime() - t_phase;
    t1 =  t_phase;
    *time_log = string( *time_log+"\tPoint cloud partitioning : "
                        +std::to_string(t_phase)+" s\n"           );

    if (output_path)
        *outputfile = output_path;

    MPI_Barrier(MPI_COMM_WORLD);

    *inputfile  = "point-cloud-strip";

//-----------------------------------------------------------------------------------//
//---- Main algo for meshing -----
//-----------------------------------------------------------------------------------//

    #include "./../lib/TopiiVolMeshAlgo1D2D3D.hpp"

//-----------------------------------------------------------------------------------//
//---- Time  -----
//-----------------------------------------------------------------------------------//
/**/
    MPI_Barrier(MPI_COMM_WORLD);
    if(mpirank==0)
        {
            cout << "                                                               \n"
                 << " *============================================================*\n"
                 <<  "  Time-log:\n"
                 << *time_log                                  
                 <<  "\tThe program finished in   : " << t1 << " s\n"
                 << " *============================================================*\n"
                 << "                                                               \n";
        }

    MPI_Finalize();

    return 0;
}
