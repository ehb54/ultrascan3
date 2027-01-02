=======================================
Enter New Buffer Tab
=======================================

.. toctree:: 
  :maxdepth: 3

.. contents:: Index
  :local: 

**Panel Tab Options:**

* `Select Buffer <buffer_select>`- A panel whose primary purpose is to select a buffer to return to the caller.
* :ref:`Enter New Buffer <enter-new-buffer>` - A panel whose primary purpose is to enter a brand new buffer, defined mostly by specifying components and each one's concentration.
* `Edit Existing Buffer <buffer_edit>`- A panel whose primary purpose is to change non-hydrodynamic characteristics of an already existing buffer.
* `Settings <buffer_settings>`- A panel whose primary purpose is to set Database-or-Disk input, the investigator; or to synchronize the local buffer components file from the database.

Enter New Buffer Panel
=======================

.. _enter-new-buffer: 

Using this panel, you can create a new buffer in the current database or on the local disk. Most commonly, you select a set of buffer components in the provided list. As each is selected, you enter its concentration. After providing a description for the new buffer, you can click on the Accept button to upload the buffer to the DB or to local disk and to return to the Select Buffer panel.

As with all panels, a set of tabs allows you to navigate to other panels in order to perform specialized subtasks relating to buffer management. Links to and summaries of the panels are given in the final section of this page.

.. image:: ../_static/images/buffer_new.png
    :align: center

.. rst-class:: 
    :align: center

    **Enter New Buffer Panel**


Buffer New Functions:
------------------------

.. list-table::
    :widths: 20 50
    
    * - **Description Enter**
      - A new and unique description for a buffer to create.
    * - **(all components list, left-side)**
      - The items listed on the left are descriptions of all available buffer components. Click on one to select it as a component to add to the new buffer. Then enter its concentration in the box above.
    * - **(buffer components list, right-side)**
      - The items listed on the right side are the components added so far to the buffer. An item may be removed by double-clicking on it.
    * - **Manual unadjusted Density and Viscosity**
      - Check this box to allow entry of Density and Viscosity values that override any values computed for the sum of buffer components or that define the values for a buffer with no components, such as water only.
    * - **Density value set by components choice.** 
      - It is also editable here (if "Manual..." is checked).
    * - **Viscosity value set by components choice.** 
      - It is also editable here (if "Manual..." is checked).
    * - **pH** 
      - pH value for the new buffer. It may be modified here.
    * - **Compressibility**
      - The compressibility of the new buffer. It may be modified here.
    * - **Switch to cosedimenting buffer dialog** / **Switch to normal buffer dialog**
      - Click this button to switch the panel between normal mode and
        :ref:`co-sedimenting / band-forming buffer <cosedimenting-buffers>` mode, with separate component lists for
        the overlaying solution (band-forming reservoir) and the lower solution. If any components have already been
        entered, a confirmation prompt warns that switching modes clears all entered components in either direction.
    * - **Cancel**
      - Close the panel and return to the :doc:`Select Buffer <buffer_select>` panel with no new buffer created.
    * - **Accept**
      - Close the panel and return to the :doc:`Select Buffer <buffer_select>` panel with the new buffer selected.
    * - **Enter Spectrum**
      - This button brings up a :ref:`Manage Spectrum dialog <manage-buffer-spectrum>` to set a Wavelength/Extinction profile.


.. note::
    Please enter the concentration of (component) in (unit): Enter a concentration for the currently selected component. Choose a value within the component range, then hit the keyboard Return key to add the component.


Add New Buffer Steps
=====================


Once the new buffer has been sufficiently defined, the **Accept** button becomes enabled. Clicking on it causes the buffer to be added to the DB or the local disk and causes a return to the :ref:`Select Buffer <select_buffer>` panel with the new buffer selected. 


.. _add-buffer-spectrum:

Add Buffer Spectrum 
=====================

A Spectrum of the buffer can be added to each buffer using the **Enter Spectrum** Button. 

- Manually add single wavelength data by clicking **Enter Manually**.
- Upload a new spectrum in CSV, TXT, DAT, or DSP format by clicking **Upload from Disk** and selecting a file from the file manager. 
- Open the Spectrum Fitter 


.. _manage-buffer-spectrum:

.. image:: ../_static/images/buffer_new_spectrum.png
    :align: center

.. rst-class:: 
    :align: center

    **Edit Existing Buffer Setting**


.. _cosedimenting-buffers:

Co-sedimenting and Band-Forming Buffers
=======================================

In a band-forming centerpiece, the solution in the reservoir is layered on top of the solution in the sector.
If the two solutions differ in composition, the density and viscosity of the buffer vary with radius and time.
To describe such a buffer, click **Switch to cosedimenting buffer dialog** (click **Switch to normal buffer
dialog** to return; if components have been entered, a confirmation prompt warns that switching modes clears them
in either direction). For each component, enter its name and its concentration (mM), then click **New Component**
at one of the two lists. Double-click a list entry to remove it.

Overlaying and Lower Components
-------------------------------

* **Overlaying cosedimenting Components** (upper list): components loaded into the reservoir of the
  band-forming centerpiece.
* **Cosedimenting Components** (lower list): components dissolved in the solution in the main sector channel.

Layer Splitting and Base Buffer
-------------------------------

If the same component appears in both lists, only the concentration excess forms a gradient, on top of the
concentration common to both layers:

* Higher concentration in the overlay: an excess of ``c_up - c_lo`` in the overlay.
* Higher concentration in the lower solution: an inverted excess of ``c_lo - c_up`` in the lower solution.
* Equal concentrations: no gradient.

Lower-only components which neither diffuse nor sediment, together with the components at equal concentration
in both layers, form the **base buffer**.

After you click **Accept**, a series of prompts asks for the remaining values:

#. If more than one component is lower-only, in excess in the lower solution, or present at equal concentration
   in both layers: the sedimentation coefficient (S), diffusion coefficient (cm²/s), and vbar (cm³/g) of each
   component which is only, or in excess, in the lower solution. Leave these at zero for a component which
   neither diffuses nor sediments. A single lower-only component (not also present in the overlay) is taken as
   part of the base buffer without asking.
#. The density (g/cm³) and viscosity (cP) of the base buffer at 20 °C. Enter the values of the solution listed
   in the prompt only. The contributions of the other components are added from their own coefficients, so
   including them here would count them twice.
#. For each overlaying component and each lower component outside the base buffer: the sedimentation
   coefficient, diffusion coefficient, vbar, and five density and five viscosity coefficients.

The base buffer must not be empty. If no component qualifies, the buffer is rejected.

A diffusion coefficient entered in these prompts must not be negative; zero is accepted.

Co-diffusing and Co-sedimenting Components
------------------------------------------

* **Co-diffusing** components (s = 0 and D ≠ 0), whether in excess in the overlay or in the lower solution,
  are modeled analytically. A cylindrical Fourier-Bessel series gives their radial concentration gradient, and
  from it the local density and viscosity. Excess in the lower solution diffuses upward into the band and
  enters the series with negated weights.
* **Co-sedimenting** components (s ≠ 0) are simulated explicitly with the Lamm equation solver. Their
  simulated concentration profiles contribute to the density and viscosity seen by the solutes.

Polynomial Coefficients and Temperature
---------------------------------------

At a local concentration *c* (mol/L), a component adds the following increment to the density, or to the
viscosity, of the base buffer at 20 °C::

   k1*sqrt(c) + k2*c + k3*c^2 + k4*c^3 + k5*c^4

Here ``k1`` to ``k5`` are density (or viscosity) coefficients 1 to 5, all specified at 20 °C. Enter them
**unscaled**, with *c* in mol/L: the units are ``g/(cm³·M^p)`` for density and ``cP/M^p`` for viscosity, where
``p`` = 1/2, 1, 2, 3, 4 is the power of *c* that the coefficient multiplies. This differs from standard buffer
components, whose coefficients carry powers-of-ten scaling factors.

The resulting density and viscosity are converted to the run temperature with the corresponding ratios for water. The
diffusion coefficients of co-diffusing components are scaled with ``T / eta_w(T)`` relative to 20 °C, where
``eta_w`` is the viscosity of water, following the temperature history of the run.

Solver Requirement and Assumptions
----------------------------------

Co-diffusing and co-sedimenting gradients are evaluated only by the **ASTFVM** finite-volume solver. Standard
ideal ASTFEM fits do not apply them. Select :doc:`Band-forming Centerpiece <../simparams>`, enter the
band-loading volume (which determines the thickness of the overlay), and select the **ASTFVM** mesh type for
the simulation or analysis.

The model has these limits:

* Pressure-driven compressibility of the co-solutes is not modeled. The buffer **Compressibility** must be
  zero, because the solver cannot combine it with these gradients.
* Chemical equilibrium between solutes and co-solutes is not coupled to the gradients.

.. note::

   Using the database for buffers requires the updated UltraScan database schema and stored procedures from
   ``ehb54/us3_sql#65``: the ``buffercosedLink`` table and the updated buffer stored procedures, including
   ``get_cosed_components`` and ``delete_buffer_cosed_components``. Without that update, even plain buffers
   fail to load from or update in the database.

.. _manual_spectrum:
