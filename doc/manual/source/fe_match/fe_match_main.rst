===========================================
Finite Element Model Viewer Module
===========================================

.. toctree:: 
    :maxdepth: 3

.. contents:: Index
    :local: 


This module is used to display, and export FE solutions fitted to velocity experiments by various methods. The program can import models from *finite element nonlinear fitting sessions*, from *2-dimensional spectrum analysis* fits, from *genetic algorithm* fits, and from *C(s)* fits. The program will then compare the fitted model to the experimental data and display residual plots, sedimentation and diffusion coefficient distributions, as well as molecular weight distributions. The model can be displayed as a 3-dimensional plot showing the partial concentrations mapped onto a 2-dimensional grid of any two of the following parameters: s, D, f, f/f :sub:`0` , and MW. Residual plots including deconvoluted time- and radially-invariant noise plots can also be displayed. The results can be saved for inclusion into a velocity result report.


.. image:: ../_static/images/fe_match.png
  :align: center

.. rst-class:: center

    **Compare Experiment to Finite Element Solution**


.. image:: ../_static/images/fe_match_simulated.png
  :align: center

.. rst-class:: center

    **Simulated Finite Element Solution**


The main **Compare Experiment to Finite Element Solution** window may need additional controls  when the model loaded includes Reversible Associations (RA). These controls can be revealed using the :doc:`Advanced Analysis Controls <fe_match_adv>` button to invoke a separate dialog.

Noise Vector Selection 
============================

.. _manage-noise:

When the **Noise Dialog Level** in the :ref:`Configuration and Preferences setting <adv-change>` is enabled (1), the user can select the noise profiles to simulate the data with. 


.. image:: ../_static/images/noise_prompt.png
  :align: center

.. rst-class:: center

    **Noise Vector prompt**

**No** - no noise will be selected, model will be simulated without noise correction, 

**Yes** - User will be prompted to select the noise vector. 

.. image:: ../_static/images/noise_vec_db.png
  :align: center

.. rst-class:: center

    **Noise Vector Database Load**

.. note::
  The model siblings are ordered with the most recently fitted noise first and the earlier noise profiles last. Select the appropriate noise for the model and click **Load**.

FE Viewer Functions
=======================

.. list-table::
  :widths: 20 50
  :header-rows: 0

  * - **Load Experiment** 
    - Click here and, in the resulting :ref:`Load Data Dialog <fe-data-loader>`, select an edited data set to load.
  * - **Run Details**
    - Pop up a dialog showing :doc:`Run details <../run_details>`.	
  * - **Latest Data Edit** 
    - Uncheck to allow choosing an edit other than the latest one for the raw experimental data.
  * - **Database**
    - Select to specify data input from the database.	
  * - **Local Disk** 
    - Select to specify data input from local disk.			
  * - **Load Model**
    - Load model data, choosing a model in a :ref:`Model Loader dialog <fe-data-loader>` . If appropriate noise exists, you may also be presented with a :ref:`Noise Loader dialog <manage-noise>` to select time-invariant and/or radially-invariant noise vector(s) to load.
  * - **Simulate Model** 
    -  Run a simulation and display results. When the experiment's solution buffer includes co-sedimenting or co-diffusing components (or when the model includes non-ideal concentration dependence or co-sedimenting solutes), the **ASTFVM** finite-volume solver and **Moving Time Grid** are required and enforced automatically. Only the first model component's ``sigma`` and ``delta`` are checked to decide whether a model is non-ideal. For details on the results of clicking this button, see :doc:`Simulate Model Results <fe_match_simulate>`.
  * - **View Data Report**
    - Generate a report and display or refresh it in a report window.
  * - **Save Data**
    - Generate reports and save to file.


**Simulation Plot**: Bar plot of the selected distributions. The choices are as follows:


.. grid:: 2
  :gutter: 2 

  .. grid-item:: 

    .. image:: ../_static/images/residuals.png
      :align: left
      :width: 100%

    **Residuals**

  .. grid-item:: 
  
    .. image:: ../_static/images/s20W_bar.png
      :width: 100%
      :align: right 

    s :sub:`20,w` distribution


.. grid:: 2
  :gutter: 2 

  .. grid-item:: 

    .. image:: ../_static/images/MW-bar.png
      :align: left
      :width: 100%

    **MW distribution**

  .. grid-item:: 
    
    .. image:: ../_static/images/D20W_bar.png
      :width: 100%
      :align: right

    D :sub:`20,w` distribution


**Information for this Run:**

.. list-table::
  :widths: 20 50
  :header-rows: 0
  
  * - **Run ID / Edit ID:**
    - The Run identifier string and the Edit identifier (generally a time string) are displayed for loaded edit.
  * - **Average Temperature:**
    - The average temperature over all the scans of the loaded data.
  * - **(experiment description)**
    - A text string is displayed giving a fairly detailed description of the experiment.
  	
**Cell / Channel / Wavelength:** One or more rows of data edit Triples. If more than one, click on a row to select it as the data of interest.

**Experimental Parameters (at 20°C):**

.. list-table::
  :widths: 20 50
  :header-rows: 0

  * - **Solution**
    - Click this button to open a :doc:`Solution Management <../solutions/solution_select>` that allows changes to buffer and analyte characteristics of the data set.
  * - **Density**
    - Shows the density value for the loaded experiment. Click the Solution button to open a dialog in which density and other values may be changed.
  * - **Viscosity**
    - Shows the viscosity value for the loaded experiment. Click the Solution button to open a dialog in which viscosity and other values may be changed.	
  * - **Vbar**
    - Shows the vbar value for the loaded experiment. Click the Solution button to open a dialog in which vbar and other values may be changed.
  * - **Compressibility**
    - Compressibility value for the loaded experiment. The value shown here is set in Solution/Buffer dialogs, but may also be modified in this text box.
  * - **Variance:**
    - Variance value (square of RMSD) for residuals.
  * - **RMSD:**
    - Root-Mean-Square-of-Differences for residuals.
  * - **Advanced Analysis Controls**
    - Click to reveal :doc:`Advanced Analysis Controls <fe_match_adv>`, with options to set simulation points, band-loading volume, mesh type (ASTFEM, Claverie, Moving Hat, or ASTFVM), and grid type (Moving or Constant). For co-sedimenting buffers and non-ideal models, **ASTFVM** and **Moving Time Grid** are required and enforced automatically.
  * - **3D Plot**
    - Show a dialog of plot controls for a 3-dimensional model plot. See :doc:`3-Dimensional Plot Controls Details <../3d_plot>`.
  * - **Residual Plot**
    - Show a plot dialog with a more advanced set of data/residuals/noise plots. See :doc:`Simulate Model Results <fe_match_simulate>`.


**Window Controls**


.. list-table::
  :widths: 20 50
  :header-rows: 0 

  * - **Reset** 
    - Indicate that window is reset and the plots are initiated.
  * - **Help** 
    - Display this detailed van Holde-Weischet Analysis help.
  * - **Close** 
    - Close all windows and exit.
