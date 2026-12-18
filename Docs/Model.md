# Planet generation and evolution

This chapter describes the equations implemented by DeriviaSim. It is a
procedural model for fictional worlds. The equations below are also the
contract for an independent reader of derivia.crust.v2. Configuration
version 1 and snapshot version 2 are separate version numbers.

## From seed to history

```mermaid
flowchart TD
  A[Seed, controls and composition tables] --> B[Equal-area sampling]
  B --> C[Plate assignment and initial stacks]
  C --> D[Rotate 3 x N parcel matrices by plate]
  D --> E[Immutable step]
  E --> F[Gap and boundary rules]
  E --> G[Magma and fluid rules]
  E --> H[Drainage and erosion]
  F --> I[Ordered withdrawals]
  G --> I
  H --> I
  I --> J[Deposit and reconcile all reservoirs]
  J --> K{Mass and history valid?}
  K -->|No| L[Reject candidate state]
  K -->|Yes| M[Commit and notify observers]
  M -->|Next step| D
  M -->|Finished| N[Evaluate field and serialize snapshot]
  N --> O[Atlas replay and independent audit]
```

Positions are planet-fixed Cartesian directions. Positive X crosses
Greenwich, Z points north, and positive longitude runs toward Y. Time
runs forward from generation in Myr. The code uses kilograms for mass,
meters for elevation and square meters for area. It converts radius
from kilometers and plate speed from centimeters per year.

## 1. Sampling and plate rotation

### Coordinate conventions

In DeriviaCore/Math/Sphere/Coordinates.hpp each column of a $3\times N$
matrix is one point. Geographic columns contain longitude $L$ and
latitude $B$ in degrees followed by radius $r>0$. Spherical columns
contain radius, colatitude and azimuth in that order. Angles there are
radians. Cartesian columns contain $x,y,z$ in the same units as $r$.

$$
\begin{aligned}
\theta&=(90-B)\pi/180,\qquad \lambda=\operatorname{wrap}_{[-\pi,\pi)}(L\pi/180),\\
(x,y,z)&=r(\sin\theta\cos\lambda,\sin\theta\sin\lambda,\cos\theta),\\
\rho&=\sqrt{x^2+y^2},\qquad r=\sqrt{\rho^2+z^2},\\
\theta&=\operatorname{atan2}(\rho,z),\qquad
\lambda=\operatorname{wrap}_{[-\pi,\pi)}(\operatorname{atan2}(y,x)),\\
L&=180\lambda/\pi,\qquad B=90-180\theta/\pi.
\end{aligned}
$$

Both scalar and batch conversions set longitude to zero at exact poles,
map positive 180 degrees to negative 180 and reject the origin. Latitude
must lie in $[-90,90]$. For example, GeographicToCartesian followed by
RotateBatch and CartesianToGeographic preserves column order and radii.
Trigonometric conversions act elementwise. Rotation uses a shared matrix.

### Grid geometry

For $n$ rings the grid width is 2n. A parcel's initial ID is its row-major
cell index. For zero-based column x, north-to-south row y and radius R
in meters, the geometry is

$$
\begin{aligned}
N&=2n^2, & A&=\frac{4\pi R^2}{N},\\
z&=1-\frac{2(y+\tfrac12)}{n},&
\lambda&=2\pi\left(\frac{x+\tfrac12}{2n}-\frac12\right),\\
\mathbf p&=(\sqrt{1-z^2}\cos\lambda,\sqrt{1-z^2}\sin\lambda,z).
\end{aligned}
$$

$$
d(\mathbf p,\mathbf q)=R\operatorname{atan2}
\left(\lVert\mathbf p\times\mathbf q\rVert,\mathbf p\cdot\mathbf q\right).
$$

The surface measure is $R^2\,d\lambda\,dz$. Uniform spacing in z gives equal
areas, though polar cells become elongated. Columns wrap and latitude
ends at the poles. Edge neighbors exclude diagonals.

### Why equal-area rings?

Generation, spatial binning, gap repair and replay all share an analytic
index. Recover the column and row of a unit direction by

$$
x=\left\lfloor 2n\left(\frac{\lambda}{2\pi}+\frac12\right)\right\rfloor\bmod 2n,
\qquad y=\min(n-1,\lfloor n(1-z)/2\rfloor),\qquad i=2ny+x.
$$

This gives constant-time lookup and a single mass-to-thickness area.
It also makes edge-based rules sensitive to direction near the poles.
Atlas draws a spherical Voronoi diagram of **moving** samples [10].
These display polygons have no role in the mass ledger.

For a comparison, bisect every edge of a regular inscribed icosahedron,
normalize each midpoint, split each triangle into four and repeat $k$
times. Euler's formula gives $20\cdot4^k$ triangles and $10\cdot4^k+2$
sites. Use spherical Voronoi cells at those sites, without relaxation.
The following dimensionless ratios use the largest value divided by
the smallest. Measure great-circle distances between sites sharing a
cell edge and polygon areas in steradians before plate motion.

| Sampling | Sites | Area ratio | Neighbor distance ratio |
| --- | ---: | ---: | ---: |
| 36 equal-area rings | 2592 | 1.000 | 8.565 |
| Icosphere dual, level 4 | 2562 | 1.348 | 1.194 |

The dual has twelve pentagons and otherwise hexagons. It gives more
uniform distances for future surface transport. A versioned grid would
need stable site IDs, per-cell areas, ordered neighbors, shared edge
lengths and point location [11]. In particular, distinguish a moving
parcel's reference area from the area of a fixed transport cell. Changing
the grid silently would invalidate old initial positions during replay.

### Plate kinematics

Evolution uses a seeded MT19937 stream. A uniform draw is the integer
output divided by $2^{32}$. For a random direction draw z uniformly from
$[-1,1)$ and azimuth uniformly from $[0,2\pi)$. Sample distinct grid centers
without replacement for plate sites. Each parcel joins the site with
the largest dot product. The chosen plate persists throughout the run.

Each plate has a random Euler axis a. For configured speed v and radius
$R_{\rm km}$, angular speed is $10v/R_{\rm km}$ radians per Myr. The local velocity
falls to zero at the axis. Rotation over a step follows [1].

$$
\boldsymbol\omega=\frac{10v}{R_{\rm km}}\mathbf a,\qquad
\theta=\lVert\boldsymbol\omega\rVert\Delta t,\qquad
\mathbf P'=\mathbf Q\mathbf P,\quad \mathbf P\in\mathbb R^{3\times N_p}.
$$

$$
\mathbf Q=\cos\theta\,\mathbf I+
\sin\theta\,[\mathbf a]_\times+
(1-\cos\theta)\,\mathbf a\mathbf a^{\mathsf T},
\qquad [\mathbf a]_\times\mathbf p=\mathbf a\times\mathbf p.
$$

Each of the $N_p$ columns belongs to the same plate. Normalize columns
after rotation to suppress roundoff drift. The speed factor follows from
$1\ {\rm cm/yr}=10\ {\rm km/Myr}$.

The zero-speed case keeps p unchanged. This rotation is exact for a
constant Euler axis. A later spatial repair can translate an individual
parcel. Reconstruction therefore needs both rotations and event data.

## 2. Continents and initial mass

Build a smooth score from 16 independent random axes $\mathbf a_i$ and phases $\phi_i$.
Sort scores in descending order with stable ties. Mark the first
$\operatorname{round}(f_{\rm continental}N)$ parcels as continental. This controls
the initial fraction by area, even when the pattern changes with seed.

$$
\begin{aligned}
s(\mathbf p)&=\sum_{i=0}^{15}
\frac{\sin((3+i)\mathbf a_i\cdot\mathbf p+\phi_i)}{3+i},\\
u&=\sin(7\mathbf b\cdot\mathbf p),\qquad q=1+0.08u,\\
U&=14\,000\cdot2\,700\,Aq,\quad L=20\,000\cdot2\,900\,Aq,\\
B&=7\,000\cdot3\,000\,Aq,\\
X&=\frac{U\,f_{\rm mix}}{2}\left[1+\sin(9\mathbf c\cdot\mathbf p+u)\right].
\end{aligned}
$$

The vectors $\mathbf b,\mathbf c$ are independent random axes and
$f_{\rm mix}$ is the crust_mixing control. The factors multiplying area
are thickness in meters and density in $\mathrm{kg/m^3}$.

The two continental layers start with source vectors $(X,L-X,0)$ and
$(U-X,X,0)$, bottom first. The oceanic layer has $(0,0,B)$. Exchange X
preserves each source total. A finite mantle proxy in each parcel
starts with $(0,0,1000\,h_{\rm mantle,km}\cdot3300\,A)$. It uses the basalt
composition as a placeholder. Melt and fluid start empty.

Reference compositions [2,3] give each channel's known element mass
fractions. See the data notes for oxide conversion and coverage. A
missing analysis is unknown. It cannot establish an absence of gold
or another element.

For crust-only source totals M, the effective thickness and routing
height in meters are

$$
T=\frac{1}{A}\left(\frac{M_0}{2700}+\frac{M_1}{2900}+\frac{M_2}{3000}\right),
\qquad H=T-12\,000.
$$

H is a routing and boundary classification proxy. Atlas shows T in
kilometers. The model has no separate free sea surface.

## 3. Boundary classification and spatial repair

After rotation, group parcels by their current equal-area cells.
Compare different plates within a bin and across shared edges.
For unit directions p and q, use the following local frame.

$$
\begin{aligned}
\mathbf m&=\frac{\mathbf p+\mathbf q}{\lVert\mathbf p+\mathbf q\rVert},&
\mathbf e&=\frac{\mathbf q-\mathbf p}{\lVert\mathbf q-\mathbf p\rVert},\\
\mathbf u&=R(\boldsymbol\omega_q-\boldsymbol\omega_p)\times\mathbf m,\\
v_n&=\mathbf u\cdot\mathbf e,&
v_s&=\left|\mathbf u\cdot(\mathbf m\times\mathbf e)\right|,\\
\ell&=\max\left(d(\mathbf p,\mathbf q),\frac{\sqrt A}{4}\right),&
\varepsilon&=\frac{|v_n|\Delta t}{\ell},\\
f_b&=\min\left(0.20,1-e^{-k_b\varepsilon}\right).
\end{aligned}
$$

Here $v_n$ is signed opening, $v_s$ is shear speed and $k_b$ is
boundary_response. A contact is transform if $v_s > r_s |v_n|$, with
$r_s$ set by transform_ratio.

Skip coincident or antipodal pairs and negligible motion. A zero
boundary response disables the entire boundary operator. The game
rules adapt procedural contact categories from [4].

| Test, in evaluation order | Event and destination |
| --- | --- |
| shear exceeds transform_ratio × absolute opening | Transform. Record shear without exchanging mass. |
| Positive opening | Rifting. Take from the side with the larger top mantle batch and feed the opposite melt stack. |
| Convergence, lower side below the datum | Subduction. Send the thinner side's crust to the opposite mantle. |
| Other convergence | Collision. Transfer from the thinner side to the thicker crust. |

Per donor, keep the candidate with largest absolute normal speed.
The request is the fraction above times the whole source stack mass.
Transform events are independent. Recorded speeds divide meters per
Myr by 10,000 to give cm/yr.

The gap operator scans empty bins in index order. It reserves the nearest
surplus parcel from an edge neighbor within $k_{\rm gap}\sqrt A$ (with gap_reach as $k_{\rm gap}$) and records
a relocation to the empty center. A donor bin keeps at least one parcel.
This local heuristic addresses the sampling problem in [5]. It can leave
holes and does not solve the article's continuous correction equation.
Boundary and erosion requests still use the original rotated positions.

## 4. Rock cycle and element partitioning

All processes see the same rotated, pre-transfer state. A newly created
melt cannot be emplaced until a later step. Reservoir stacks are consumed
from the newest layer downward. A transfer spanning layers produces one
event per parent.

| Path | Trigger | Rule |
| --- | --- | --- |
| Mantle → melt | The top mantle layer was deposited after generation | Selective melting of a fraction of the entire stack |
| Melt → crust | Melt available | Bulk emplacement |
| Melt → fluid | Melt available | Selective leaching |
| Fluid → crust | Fluid available | Bulk precipitation |

For rate k per Myr, each pathway requests the following mass from its
source inventory S. The 45% cap leaves room for two competing melt sinks.

$$
m_{\rm request}=S\,\min(0.45,1-\exp(-k\Delta t)).
$$

Before differentiation, element j has mass $m_j$ for the
known reference fractions C. Bulk transfer of fraction f carries $f m_j$.
For a selective transfer use the batch partition rule in [6].

$$
m_j=\sum_{i=0}^{2}M_i C_{ij},\qquad
b_j(f)=\frac{f}{D_j(1-f)+f},\qquad
m_j^{\rm out}=m_j b_j(f).
$$

$$
\sum_j m_j^{\rm out}=m_{\rm request,layer},\qquad
m_j^{\rm residue}=m_j-m_j^{\rm out},\qquad
b'_j(f)=\frac{D_j}{[D_j(1-f)+f]^2}>0 .
$$

Positive partition coefficients make the scalar sum monotone. For the
smaller residue the identity $1-b_j(f;D_j)=b_j(1-f;1/D_j)$ avoids
subtracting two large, nearly equal numbers.

D below one enriches the product. D above one retains the element.
For example, at trial f = 0.1 and D = 0.25 the share is about 0.308.
A 10% bulk request does not fix f to 0.1. The ledger solves the sum
constraint by bisection. Near complete removal it solves the smaller
residue directly with reciprocal D, avoiding catastrophic cancellation.

The three source channels are debited proportionally. Differentiated
layer and event records carry explicit element masses. Always prefer
those over the reference estimate. D is a game parameter shared between
melting and leaching. The model does not resolve temperature-dependent
phase equilibria, actual mineral identity or ore grade.

## 5. Drainage and erosion

Choose the lowest parcel in the current or edge-adjacent cells. Only
positive H drains, and flow requires a strict descent. Process parcels
in descending height, propagating each contributing area G, initialized
to A, to its downstream neighbor. A local linear stream-power
approximation inspired by [7] holds downstream height fixed for one step.

$$
G_i=A+\sum_{j:\,\mathrm{sink}(j)=i}G_j,\quad
h_i=H_i-H_{\mathrm{sink}(i)},\quad
\frac{dh_i}{dt}=-K\sqrt{G_i}\frac{h_i}{\ell}.
$$

$$
\begin{aligned}
d_0&=\min(E\Delta t,H_i,0.25h_i),\\
d_1&=h_i\left(1-e^{-K\Delta t\sqrt{G_i}/\ell}\right),\\
d&=\begin{cases}\min(d_0,d_1)&K>0,\\d_0&K=0,\end{cases}\\
m_{\rm sediment}&=2700\,A\,d .
\end{aligned}
$$

$E$ is erosion_m_myr, $K$ is stream_power_per_myr, and $\ell$ is the
distance to the receiving parcel with the same lower bound as a contact.

The length floor $\ell$ is the same as in the boundary solver. Turning off
stream power retains capped erosion. Set erosion_m_myr to zero to stop
erosion entirely. Sediment retains the source composition.

## 6. Commit and reconstruct a geological step

Rotate a candidate state, collect requests, apply relocation and
withdrawals, then append deposits in event order. An overdraw rejects
the candidate. For each source channel and known element, the acceptance
condition is

$$
\left|M_{\rm after}-M_{\rm before}\right|
\leq 10^{-10}\max(1\,\mathrm{kg},M_{\rm before}).
$$

For an origin $o$, its initial deposited mass must be accounted for by
its remaining mass and all direct children, component by component.

$$
\mathbf m_o^{\rm birth}=\mathbf m_o^{\rm end}
+\sum_{e:\,\mathrm{parent}(e)=o}\mathbf m_e .
$$

A differentiated layer also checks its mass closure to $10^{-9}$ relative
to $\max(1\,\mathrm{kg},m_{\rm layer})$. These are numerical checks on modeled stock.
They cannot validate geological accuracy.

Every initial layer has a unique origin. A deposit's origin is its event
ID. For a layer born by elapsed time t, reconstruct its inventory by
adding subsequent debits to its surviving mass. A missing survivor has
zero final mass.

$$
\mathbf m_o(t)=\mathbf m_o^{\rm end}
+\sum_{\substack{\mathrm{parent}(e)=o\\t_e>t}}\mathbf m_e,
\qquad t_o\leq t\leq t_{\rm end}.
$$

Compute this identity separately for source and elemental masses.
Identify the parcel and stack from the survivor or withdrawal endpoint.
Order layers by origin. Positions use the most recent relocation at or
before t, or the grid center at generation, followed by Euler rotation
for the remaining time. The viewer tests compare this inversion with
independent C++ stops. See the Atlas guide for the workflow.

## 7. Magnetic field

The procedural model uses a separate seed stream (seed XOR 0xdabbad00).
Let $b=-1000B_{\rm eq}$ in nT for equatorial_field_uT, $\alpha$ be tilt and $\psi$ the random
magnetic longitude. The dipole coefficients are

$$
g_{10}=b\cos\alpha,\qquad
g_{11}=b\sin\alpha\cos\psi,\qquad
h_{11}=b\sin\alpha\sin\psi .
$$

$$
g_{nm},h_{nm}\sim \mathcal U\left[-\frac{|b|f_{\rm multi}}{n^2},
\frac{|b|f_{\rm multi}}{n^2}\right],\qquad 2\le n\le6,\quad h_{n0}=0.
$$

For degrees 2–6, independent signed uniform draws scale the higher
coefficients by $b f_{\rm multi}/n^2$. All h terms of order zero
vanish. The Earth preset takes 104 pairs through degree 13 from [8].

For position in reference radii, colatitude θ and longitude λ, use the
Schmidt semi-normalized basis without the Condon–Shortley phase [9].

$$
S_{nm}=\sqrt{(2-\delta_{m0})\frac{(n-m)!}{(n+m)!}} .
$$

$$
V(r,\theta,\lambda)=
\sum_{n=1}^{n_{\max}}\sum_{m=0}^{n}
\frac{S_{nm}P_n^m(\cos\theta)}{r^{n+1}}
\left[g_{nm}\cos(m\lambda)+h_{nm}\sin(m\lambda)\right],
\qquad\mathbf B=-\nabla V .
$$

The kernel uses $r=\lVert\mathbf x\rVert$ in reference radii. Define
$Z_{nm}=r^nP_n^m(\cos\theta)e^{im\lambda}$, with $Z_{00}=1$ and
$Z_{nm}=0$ when $m>n$. Cartesian coordinates give the recurrence

$$
\begin{aligned}
Z_{nn}&=(2n-1)(x+iy)Z_{n-1,n-1},\\
Z_{nm}&=\frac{(2n-1)z Z_{n-1,m}-(n+m-1)r^2 Z_{n-2,m}}{n-m},
\quad m<n .
\end{aligned}
$$

For $n=1,m=0$ the second numerator term is zero.
Multiply $g_{nm}\Re Z_{nm}+h_{nm}\Im Z_{nm}$ by
$S_{nm}/r^{2n+1}$ before differentiation.

The implementation evaluates equivalent Cartesian solid harmonics and
uses Eigen automatic differentiation. This avoids a longitude singularity
at the poles. The snapshot samples B only at final positions. Atlas
reports magnitude in µT by dividing the vector norm by 1000.

## 8. Reusable differential operators

DeriviaCore/Math/Calculus.hpp takes derivatives supplied by the caller.
These tools are available to geological operators. The contact rules
above do not require a global PDE solve. LeastSquares uses column-pivoted
QR and rejects underdetermined or rank-deficient systems.

$$
\hat{\mathbf x}=\arg\min_{\mathbf x}\lVert A\mathbf x-\mathbf b\rVert_2^2,
\qquad A\Pi=QR,\quad R\Pi^{\mathsf T}\hat{\mathbf x}=Q^{\mathsf T}\mathbf b
$$

Here $Q$ has orthonormal columns in the thin factorization. For a scalar
$f$, velocity $\mathbf v$, Jacobian $J_{ij}=\partial_j v_i$ and Hessian $H_f$,

$$
\begin{aligned}
D_t f&=\partial_t f+\mathbf v\cdot\nabla f,&
\Delta f&=\operatorname{tr}H_f,\\
\nabla\cdot\mathbf v&=\operatorname{tr}J,&
\nabla\times\mathbf v&=(J_{32}-J_{23},J_{13}-J_{31},J_{21}-J_{12}).
\end{aligned}
$$

For a regular surface chart $\mathbf X(u^1,u^2)$, write subscripts for
partial derivatives. The first and second fundamental forms have
coefficients $g_{ij}$ and $b_{ij}$. Repeated indices below are summed,
and $g^{ij}$ denotes an entry of the inverse metric.

$$
\begin{aligned}
\mathbf n&=\frac{\mathbf X_1\times\mathbf X_2}{\lVert\mathbf X_1\times\mathbf X_2\rVert},\\
g_{ij}&=\mathbf X_i\cdot\mathbf X_j,\qquad b_{ij}=\mathbf n\cdot\mathbf X_{ij},\\
\Gamma^k_{ij}&=g^{k\ell}\mathbf X_\ell\cdot\mathbf X_{ij},\\
\Delta_g f&=g^{ij}(\partial_i\partial_j f-\Gamma^k_{ij}\partial_k f).
\end{aligned}
$$

Switch charts at a coordinate singularity. A unit sphere with outward
normal gives $b=-g$ and $\Delta_g z=-2z$, used in the regression tests.

## References and scope

1. [GPlates finite rotations](https://www.gplates.org/docs/pygplates/generated/pygplates.FiniteRotation.html). Euler pole representation.
2. [Rudnick and Gao, 2014, Composition of the Continental Crust](https://doi.org/10.1016/B978-0-08-095975-7.00301-6). Continental reference compositions.
3. [Gale et al., 2013, The mean composition of ocean ridge basalts](https://doi.org/10.1029/2012GC004334). Oceanic reference composition.
4. [Cortial et al., 2019, Procedural Tectonic Planets](https://doi.org/10.1111/cgf.13614). Procedural contacts.
5. [Tackley, 2025, The tracer nudging method](https://doi.org/10.5194/gmd-18-8651-2025). Sampling artifacts.
6. [pyMelt chemistry implementation](https://pymelt.readthedocs.io/en/latest/_modules/pyMelt/chemistry.html). Batch partitioning.
7. [Physically-based analytical erosion for fast terrain generation, 2024](https://www-sop.inria.fr/reves/Basilic/2024/TGSC24/). Stream-power approximation.
8. [IAGA IGRF-14 coefficients](https://www.ngdc.noaa.gov/IAGA/vmod/coeffs/igrf14coeffs.txt). Epoch 2025.0.
9. [SHTOOLS real spherical harmonics](https://github.com/SHTOOLS/SHTOOLS/blob/master/docs/pages/mydoc/real-spherical-harmonics.md). Normalization conventions.
10. [D3 spherical Voronoi](https://github.com/Fil/d3-geo-voronoi). Display geometry and mesh comparison.
11. [MPAS mesh specification](https://mpas-dev.github.io/files/documents/MPAS-MeshSpec.pdf). Reference for unstructured mesh connectivity.
