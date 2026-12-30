//! \file us_mpi_mc_timing.h
//! \brief Wall-time estimate of the Monte Carlo iterations that still fit.
#ifndef US_MPI_MC_TIMING_H
#define US_MPI_MC_TIMING_H

#include <algorithm>

//! \brief Result of us_mpi_mc_time_estimate()
struct US_MPI_McTimeEstimate
{
      bool valid           = false; //!< False if no time has elapsed to judge by
      bool reduce          = false; //!< The allowed time would be exceeded
      int  mins_so_far     = 0;     //!< Elapsed time, minutes (rounded up)
      int  mins_left_allow = 0;     //!< Allowed minutes remaining
      int  mc_iters_left   = 0;     //!< Estimated iterations left, in whole group passes
      int  mc_iters_estim  = 0;     //!< Estimated total iterations that fit
      int  ac_iters_left   = 0;     //!< Iterations left after a reduction
      int  mc_iterations   = 0;     //!< MC iterations to run
};

//! \brief Estimate whether the remaining Monte Carlo iterations fit in the
//!        maximum wall time.
//! \param secs_so_far   Seconds since the start;  if not positive (too little
//!                      elapsed, or the clock stepped back) nothing is estimated
//! \param max_walltime  Maximum wall time, minutes
//! \param mc_iteration  MC iterations run so far
//! \param mc_iterations MC iterations to run
//! \param mgroup_count  Number of master groups (positive)
inline US_MPI_McTimeEstimate us_mpi_mc_time_estimate( long long secs_so_far,
                                                      int       max_walltime,
                                                      int       mc_iteration,
                                                      int       mc_iterations,
                                                      int       mgroup_count )
{
   US_MPI_McTimeEstimate est;
   est.mc_iterations = mc_iterations;

   if ( secs_so_far <= 0 )
   {
      return est;
   }
   est.valid           = true;
   est.mins_so_far     = static_cast<int>( ( secs_so_far + 59 ) / 60 );
   est.mins_left_allow = max_walltime - est.mins_so_far;
   est.mc_iters_left   = static_cast<int>( ( static_cast<long long>( est.mins_left_allow ) * mc_iteration ) / est.mins_so_far );
   est.mc_iters_left   = ( est.mc_iters_left / mgroup_count ) * mgroup_count;
   est.mc_iters_estim  = mc_iteration + est.mc_iters_left;

   if ( est.mc_iters_estim < mc_iterations && est.mc_iters_left < 4 )
   { // In danger of exceeding allowed time:  reduce MC iterations
      est.reduce        = true;
      const int limit   = std::max( mc_iteration, est.mc_iters_estim - 2 );
      est.ac_iters_left = ( ( limit - mc_iteration ) / mgroup_count ) * mgroup_count;
      est.mc_iterations = mc_iteration + est.ac_iters_left;
   }
   return est;
}

#endif
