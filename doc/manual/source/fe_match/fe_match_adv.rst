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
    -  Specify the band-loading volume in microliters (``µL``; 0 to 20 µL, default 15.0 µL for band-forming centerpieces). Values of 0.5 µL or less (including 0) treat the cell as a standard non-band-forming centerpiece.
  * - **Parameter:**
    -  Choose a parameter value.
  * - **(mesh type)**
    -  Select from one of several mesh types, including Adaptive Space Time Mesh (ASTFEM), Claverie Mesh, Moving Hat Mesh, user File (``<appBaseDir>/etc/mesh.dat``), or AST Finite Volume Method (ASTFVM). When the experiment's buffer contains co-sedimenting or co-diffusing components or nonzero compressibility, or when a non-ideal or co-sedimenting model is loaded, **ASTFVM** is required and enforced automatically.
  * - **(grid type)**
    -  Select a **Moving Time Grid** or **Constant Time Grid** type. When **ASTFVM** is required (co-sedimenting, compressible, or non-ideal runs), **Moving Time Grid** is required and enforced automatically.
  * - **Help**
    -  Display this and other documentation. 
  * - **Cancel**
    -  Close this dialog and exit with no selections made.
  * - **Accept**
    -  Close the dialog and apply the selections made here to subsequent simulations for the current triple (selections reset to defaults when changing triples or loading a new dataset).
