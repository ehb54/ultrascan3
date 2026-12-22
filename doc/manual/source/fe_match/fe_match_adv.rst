===================================
Advanced Analysis Dialog
===================================


.. toctree:: 
    :maxdepth: 3

.. contents:: Index
    :local: 


This dialog may be invoked from US_FeMatch in order to set advanced control parameters. 

.. image:: ../_static/images/fe_match_adv.png
    :align: center


.. rst-class::
    :align: center

**FEMatch Advanced Controls Dialog**

Advanced Control Functions
---------------------------------

.. list-table::
  :widths: 20 50
  :header-rows: 0 

    
  * - **Simulation Points:**
    -  Specify the number of discretized radial grid points used in the simulation (default 200).
  * - **Band-loading Volume (µL):**
    -  Specify the band-loading volume in microliters (``µL``; 0 to 20 µL, default 15.0 µL for band-forming centerpieces). A value of 0 µL treats the cell as a standard non-band-forming centerpiece.
  * - **Parameter:**
    -  Choose a parameter value.
  * - **(mesh type)**
    -  Select from one of several mesh types, including Adaptive Space Time Mesh (ASTFEM), Claverie Mesh, Moving Hat Mesh, or AST Finite Volume Method (ASTFVM). Meshes defined in a file (``mesh.dat``) are currently disabled. When the experiment's buffer contains co-sedimenting or co-diffusing components, or when a non-ideal or co-sedimenting model is loaded, **ASTFVM** is required and enforced automatically. A model counts as non-ideal when its first component has a non-zero ``sigma`` or ``delta``; the same is true of an ASTFVM simulation without co-sedimenting buffer components. ASTFVM does not support reacting/associating models: it cannot be selected for them, and a run that requires it is refused.
  * - **(grid type)**
    -  Select a **Moving Time Grid** or **Constant Time Grid** type. When **ASTFVM** is required (co-sedimenting or non-ideal runs), **Moving Time Grid** is required and enforced automatically.
  * - **Help**
    -  Display this and other documentation. 
  * - **Cancel**
    -  Close this dialog and exit with no selections made.
  * - **Accept**
    -  Close the dialog and apply the selections made here to subsequent simulations for the current triple (selections reset to defaults when changing triples or loading a new dataset). The results of an earlier simulation are discarded.
