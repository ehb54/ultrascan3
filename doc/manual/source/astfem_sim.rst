==========================================
Simulation Module
==========================================

.. toctree:: 
  :maxdepth: 3

.. contents:: Index
  :local: 

This module is used to simulate an experiment using Finite Element (ASTFEM) or Finite Volume (ASTFVM) methods. A model is loaded from the database or from local disk. Simulation parameters are specified. A simulation is then calculated and displayed. The simulation may be saved as a synthetic version of raw experimental data. 
If model, buffer, and simulation parameters indicate ideal conditions, the default method is Adaptive Space Time Finite Element Method (ASTFEM). For non-ideal cases - such as concentration dependence, co-sedimenting solutes, compressibility, or :doc:`co-sedimenting / co-diffusing buffer gradients <buffer/buffer_new>` (single-speed co-sedimenting buffers and band-forming co-diffusing gradients) - the default is Adaptive Space Time Finite Volume Method (ASTFVM). Co-sedimenting and compressible buffers require ASTFVM, and ASTFVM does not support reacting/associating models. When **Save edit?** is accepted after saving, the edit record preserves the active clipping threshold and radial limit so fitting excludes clipped readings.

Simulation Process: 
====================

1. **Model Control:** First, load a model on which the simulation will be based. 
2. **Simulation Parameters:** Secondly, open a dialog to specify parameters governing the simulation (including centerpiece geometry, band-forming options, speed steps, and mesh type).
3. **Define Buffer:** Optionally, specify buffer conditions, such as density, viscosity, compressibility, or :doc:`co-sedimenting / band-forming buffer components <buffer/buffer_new>`. Selecting a compressible or co-sedimenting buffer switches the solver method to ASTFVM automatically. Normally, the buffer conditions are those of water at 20 degrees Centigrade.
4. **Start Simulation:** Initiate calculation of the specified simulation. 
5. **Display and/or Save Results:** After simulation, a variety of options are available for displaying simulation results and for optionally saving them to disk. 


.. image:: _static/images/astfem_sim.png
    :align: center

.. rst-class::
    :align: center

    **Simulation Main Window**

Simulation Functions:
==========================

.. list-table::
  :widths: 20 50
  :header-rows: 0

  * - **Model Control** 
    - Load a model from database or local disk using a :doc:`Model Editor <model_editor>` dialog. 
  * - **Define Buffer** 
    - Allows you to specify buffer conditions (including compressibility and :doc:`co-sedimenting / band-forming buffer gradients <buffer/buffer_new>`) through a :doc:`Buffer Management <buffer/index>` dialog. Defining a compressible or co-sedimenting buffer selects **ASTFVM** as the solver method.
  * - **Simulation Parameters**
    - The majority of the parameters that govern the output simulation grid, duration, band-forming centerpiece/volume, speed steps, method (ASTFEM/ASTFVM), and so on are given in the result of clicking this button: a :doc:`Simulation Parameters <simparams>` dialog.
  * - **Select Rotor**
    - Load a rotor and its calibration data by opening the :doc:`Rotor Management <rotors>` dialog.
  * - **Show Movie**
    - Have intermediate scan curves displayed in the upper right plot window during simulation calculations by checking this box. This function allows the user to select a run time which allows the analyte sediments fully. 
  * - **Use Time Correction** 
    - Specify with a check here that you want time corrections to be used in the course of simulation calculations. 
  * - **Start Simulation** 
    - Click this button to begin simulation calculations. 
  * - **Stop Simulation** 
    - If the simulation seems to be taking an inordinate amount of time and you suspect incorrect setting of parameters as the cause, you may click here to stop calculations so that you can review and modify parameters. 
  * - **Save Simulation**
    - Clicking this button leads to a standard output directory dialog in which you may specify a ./results folder on local disk into which to save a simulated raw experiment data set. After writing the simulated dataset, an optional **Save edit?** prompt lets you create corresponding solution, experiment, and edit records for direct analysis, or you can edit the dataset manually through :doc:`Edit <us_edit>`.
  * - **Help** 
    - Display this documentation. 
  * - **Close**
    - Exit this dialog. 
  * - **(status summary)** 
    - A text box displays a brief summary of model, buffer, and simulation parameters chosen thus far. 
  * - **(Simulation Window)** 
    - This plot window shows intermediate scan curves as they are generated, when "Show Movie" has been checked. 
  * - **(Saved Scans)** 
    - This plot window displays the final result of simulation calculations. 
  * - **(progress counters and bars)** 
    - Counters (**Time [s]**, **Current Speed [rpm]**, **Current Scan**, and **Component** / **RA Step**) and the progress bar illustrate ongoing progress during simulation calculation. **Current Scan** counts the intermediate movie frames plotted in the **Simulation Window** while **Show Movie** is checked (and remains 0 when **Show Movie** is unchecked).



Clip
======
