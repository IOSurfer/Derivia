# Planet generation and evolution

This chapter describes the equations implemented by DeriviaSim. It is a
procedural model for fictional worlds. The equations below are also the
contract for an independent reader of derivia.crust.v3. Configuration
version 2 and snapshot version 3 are separate version numbers.

## From seed to history

```mermaid
flowchart TD
  A[Seed, controls and composition tables] --> B[Icosphere and Voronoi dual]
  B --> C[Plate assignment and initial stacks]
  C --> D[Rotate 3 x N parcel matrices by plate]
  D --> E[Immutable step]
  E --> F[Gap and boundary rules]
  E --> G[Magma and fluid rules]
  E --> H[Drainage, erosion and hillslope diffusion]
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

### Fixed grid and moving parcels

Start from twelve normalized cyclic permutations of
$(0,\pm1,\pm(1+\sqrt5)/2)$. At every subdivision reuse one midpoint
$\mathbf p_{ij}=(\mathbf p_i+\mathbf p_j)/\lVert\mathbf p_i+\mathbf p_j\rVert$
per edge and replace each triangle by four. Coarse site IDs survive.
At mesh level $k$, the primal triangulation has

$$
F=20\cdot4^k,\qquad E=30\cdot4^k,\qquad N=10\cdot4^k+2 .
$$

Each triangle contributes one outward circumcenter. The two circumcenters
of triangles meeting at edge $ij$ are the endpoints of its Voronoi edge.
Use $\mathbf w=(\mathbf p_j-\mathbf p_i)\times(\mathbf p_k-\mathbf p_i)$
for triangle $ijk$. The angular distance and solid angle of a triangle are

$$
\begin{aligned}
\mathbf c&=\operatorname{sign}(\mathbf w\cdot\mathbf p_i)\mathbf w/\lVert\mathbf w\rVert,\\
\alpha(\mathbf u,\mathbf v)&=\operatorname{atan2}(\lVert\mathbf u\times\mathbf v\rVert,\mathbf u\cdot\mathbf v),\\
\Omega(\mathbf a,\mathbf b,\mathbf c)&=2\operatorname{atan2}
\left(|\mathbf a\cdot(\mathbf b\times\mathbf c)|,
1+\mathbf a\cdot\mathbf b+\mathbf b\cdot\mathbf c+\mathbf c\cdot\mathbf a\right).
\end{aligned}
$$

For edge endpoints $\mathbf u_e,\mathbf v_e$, site directions $\mathbf p_i$
and radius $R$ in meters, sum a fan of spherical triangles for each cell.

$$
\begin{aligned}
L_e&=R\alpha(\mathbf u_e,\mathbf v_e),\quad d_e=R\alpha(\mathbf p_i,\mathbf p_j),\\
A_i&=R^2\sum_{e\ni i}\Omega(\mathbf p_i,\mathbf u_e,\mathbf v_e),\qquad
\sum_i A_i=4\pi R^2.
\end{aligned}
$$

A parcel inherits its initial cell ID and reference area for its entire
life. In mass and thickness formulas below $A$ means that reference area.
The current bin maximizes the dot product with the moving direction.
Walk uphill through adjacent sites from coarse to fine and break exact
ties by lower ID. A single spatial index serves all operators per step.
Some bins can be empty and others can hold multiple parcels.

The fixed dual has twelve pentagons and otherwise hexagons [11].
Atlas also constructs a moving Voronoi diagram [10] for picking.
At generation these diagrams agree. After drift, only the fixed dual
defines transport edges. Version 2 snapshots use the old ring geometry.

### Resolution comparison

Before motion, measure the ratio of maximum to minimum cell area and
the same ratio for great-circle distances between edge neighbors.
The old grid divides longitude and sine of latitude uniformly.

| Sampling | Sites | Area ratio | Neighbor distance ratio |
| --- | ---: | ---: | ---: |
| 36 equal-area rings | 2592 | 1.000 | 8.565 |
| Icosphere dual, level 4 | 2562 | 1.348 | 1.194 |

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
Sort scores in descending order with stable ties. Mark the ranked prefix
whose cumulative solid angle is closest to $4\pi f_{\rm continental}$.
Include the next cell on an exact tie.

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

After rotation, group parcels by their current Voronoi cells.
Compare different plates within a bin and across shared edges.
For unit directions $\mathbf p$ and $\mathbf q$ use geodesic distance
$d(\mathbf p,\mathbf q)=R\alpha(\mathbf p,\mathbf q)$ and the following local frame.

$$
\begin{aligned}
\mathbf m&=\frac{\mathbf p+\mathbf q}{\lVert\mathbf p+\mathbf q\rVert},&
\mathbf e&=\frac{\mathbf q-\mathbf p}{\lVert\mathbf q-\mathbf p\rVert},\\
\mathbf u&=R(\boldsymbol\omega_q-\boldsymbol\omega_p)\times\mathbf m,\\
v_n&=\mathbf u\cdot\mathbf e,&
v_s&=\left|\mathbf u\cdot(\mathbf m\times\mathbf e)\right|,\\
\ell&=\max\left(d(\mathbf p,\mathbf q),\frac{\sqrt{(A_p+A_q)/2}}{4}\right),&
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
surplus parcel from an edge neighbor within $k_{\rm gap}\sqrt{A_{\rm empty}}$ (with gap_reach as $k_{\rm gap}$) and records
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

## 5. Drainage, erosion and hillslope diffusion

Choose the lowest parcel in the current or edge-adjacent cells. Only
positive H drains, and flow requires a strict descent. Process parcels
in descending height, propagating each contributing area G, initialized
to A, to its downstream neighbor. A local linear stream-power
approximation inspired by [7] holds downstream height fixed for one step.

$$
G_i=A_i+\sum_{j:\,\mathrm{sink}(j)=i}G_j,\quad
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
distance to the receiving parcel floored at $\sqrt{A_i}/4$. Turning off
stream power retains capped erosion. Set erosion_m_myr to zero to stop
stream erosion entirely. Sediment retains the source composition.

### Shared-edge transport

For a cell field $h$ and diffusivity $K$ in square meters per Myr, orient
each edge from the smaller cell ID $i$ to $j$. DiffusiveFlux evaluates
one integrated signed rate. NetInflow scatters its two contributions.
The radius cancels from the ratio of edge length to site distance.

$$
\begin{aligned}
F_e &= K\frac{L_e}{d_e}(h_i-h_j),\\
B_{ie}&=-1,\quad B_{je}=+1,\qquad q=BF,\\
\sum_i q_i&=0,\quad
\sum_i h_i q_i=-K\sum_{e=(i,j)}\frac{L_e}{d_e}(h_i-h_j)^2\le0.
\end{aligned}
$$

All other incidence entries are zero. A fixed-cell explicit field update
would use $h_i'=h_i+\Delta t\,q_i/A_i$. The instantaneous dissipation
identity does not guarantee explicit stability at arbitrary step sizes.

Hillslope uses the signed edge rates directly to retain both endpoints
in the geological journal. Sample the parcel closest to the cell center
(lowest ID on ties), use its routing height in meters and skip edges
touching empty cells. Positive flux exports from $i$, negative from $j$.
For donor parcel $p$ and its outgoing set $O_p$ use

$$
K=10^6 K_{\mathrm{km}^2/\mathrm{Myr}},\quad
w_e=2700\,|F_e|\Delta t,\quad
m_e=w_e\min\left(1,\frac{0.1 M^{\rm crust}_p}{\sum_{a\in O_p}w_a}\right).
$$

Skip zero rates. A single ledger request debits and credits the same
mass, preserving element ancestry even when a debit spans layers.
The cap protects stock. This proxy does not model a moving free surface
or resolve subcell slopes. Disable diffusion independently of drainage.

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

## 9. Conservative remapping to game cells

At a chosen epoch every moving parcel owns a nearest-site territory on
the sphere. It carries a fixed stock even as its territory changes.
The projection assumes uniform stock density *within that territory*.
It follows first-order conservative regridding [12,13]. The operation
reads the ledger and creates no new deposition events.

For a fixed dual cell $C_i$ and moving unit site $\mathbf p_j$, clip the
cell against the hemispheres that define the site's Voronoi region.

$$
\begin{aligned}
V_j&=\bigcap_{k\ne j}\{\mathbf x\in S^2:
 \mathbf x\cdot(\mathbf p_j-\mathbf p_k)\ge 0\},\\
a_{ij}&=\Omega(C_i\cap V_j),\qquad
s_j=\sum_i a_{ij},\qquad W_{ij}=a_{ij}/s_j .
\end{aligned}
$$

The fixed cell has center $\mathbf c$ and maximum corner chord radius
$r$. With nearest center-to-site chord distance $d$, only sites within
$d+2r$ can win anywhere in the cell by the triangle inequality. A sorted
Cartesian x index prunes the search. For an edge from $\mathbf a$ to
$\mathbf b$ with opposite signs of signed plane distances $u,v$, normalize
$|v|\mathbf a+|u|\mathbf b$ to obtain the great-circle intersection.
Sum triangle solid angles as in section 1. Exact duplicate sites split
their common area evenly. Drop fragments below a relative cell area of
$10^{-13}$. Reject unresolved sources or relative target gaps above
$10^{-9}$. This method assumes convex minor-arc cells.

For each surviving batch $b$ on parcel $j$ project all three provenance
channels and any explicit element masses with the same fraction.

$$
\mathbf m_{ijb}=W_{ij}\mathbf m_{jb},\qquad
\sum_i W_{ij}=1,\qquad
\sum_{i,j,b}\mathbf m_{ijb}=\sum_{j,b}\mathbf m_{jb}.
$$

Divide the projected volume by the fixed cell area for thickness.
Recompute concentrations from projected kilograms and coverage.
Averaging ppm would lose mass weighting. Moving thickness still uses
the original reference area. At generation the two views agree. After
compression or extension, a difference in thickness is expected.

### Gnomonic subcell refinement and local stratigraphy

When a fixed cell $C_i$ spans multiple parcels or plate boundaries, a
coarse column sum mixes separated tectonic domains. To resolve local
topography and outcrops without inventing mass, construct a right-handed
East-North-Up basis $(\mathbf e_i,\mathbf n_i,\mathbf c_i)$ at the cell
center $\mathbf c_i$:

$$
\mathbf e_i=\begin{cases}
\dfrac{(-c_{i,y},c_{i,x},0)}{\sqrt{c_{i,x}^2+c_{i,y}^2}}, & c_{i,x}^2+c_{i,y}^2>0,\\[6pt]
(0,1,0), & c_{i,x}^2+c_{i,y}^2=0,
\end{cases}
\qquad
\mathbf n_i=\mathbf c_i\times\mathbf e_i .
$$

Project any unit point $\mathbf x$ in the open hemisphere $\mathbf x\cdot\mathbf c_i>0$
onto the gnomonic tangent plane and subdivide the cell's bounding rectangle
$[\xi_{\min},\xi_{\max}]\times[\eta_{\min},\eta_{\max}]$ into an
$R\times R$ grid ($1\le R\le 32$, units of meters when scaled by planetary
radius $r_{\text{m}}$):

$$
(\xi,\eta)=\left(\frac{\mathbf x\cdot\mathbf e_i}{\mathbf x\cdot\mathbf c_i},
\frac{\mathbf x\cdot\mathbf n_i}{\mathbf x\cdot\mathbf c_i}\right),
\qquad
(x_{\text{east}},y_{\text{north}})=r_{\text{m}}(\xi,\eta).
$$

Each subcell $q=(r,s)$ is obtained by clipping the convex cell polygon
$C_i$ against the four great-circle half-spaces $\mathbf x\cdot(\mathbf e_i-\xi_r\mathbf c_i)\ge 0$,
$\mathbf x\cdot(\xi_{r+1}\mathbf c_i-\mathbf e_i)\ge 0$,
$\mathbf x\cdot(\mathbf n_i-\eta_s\mathbf c_i)\ge 0$ and
$\mathbf x\cdot(\eta_{s+1}\mathbf c_i-\mathbf n_i)\ge 0$; exterior tiles with
relative area $\le 10^{-13}$ are omitted. Because only contributing parcels
$J_i=\{j:a_{ij}>0\}$ intersect $C_i$, clipping each subcell boundary $T_{iq}$
against the Voronoi half-spaces of $J_i$ recovers the exact overlap solid
angles $a_{iqj}=\Omega(T_{iq}\cap V_j)$ and preserves cell totals:

$$
W_{iqj}=W_{ij}\frac{a_{iqj}}{\sum_{q'} a_{iq'j}},\qquad
\sum_q W_{iqj}=W_{ij},\qquad
A_{iq}=r_{\text{m}}^2\Omega(T_{iq}).
$$

A subcell is marked as a plate contact when its contributing parcels belong
to more than one plate ID, and takes its dominant parcel from the largest
local footprint $a_{iqj}$. Crustal layers are sorted by ascending origin ID
(oldest at the base, youngest at the surface), converted to thickness in
meters using the reference densities $(2700,2900,3000)\;\text{kg}\,\text{m}^{-3}$,
and summed relative to the $12000\;\text{m}$ oceanic datum:

$$
h_{iqb}=\frac{\mathbf m_{iqb}\cdot(1/2700,1/2900,1/3000)}{A_{iq}},\qquad
H_{iq}=\sum_b h_{iqb},\qquad
z_{iq}=H_{iq}-12000\;\text{m}.
$$

Any crustal, fluid or melt layer carrying explicit element vectors is
indexed as a traceable local deposit site (`outcrop` when exposed at zero
burial depth). This subdivision assumes uniform column density within each
moving parcel Voronoi territory and rejects resolutions outside $[1,32]$ or
cells with incomplete target coverage.

```mermaid
flowchart LR
  A[Moving parcel sites] --> B[Spherical Voronoi clipping]
  C[Fixed dual cells] --> B
  B --> D[Check coverage and normalize by source]
  D --> E[Sparse overlap rows]
  E --> F[Gnomonic R x R subcell clipping]
  G[Original stacks and event IDs] --> F
  F --> H[Subcell columns, elevation, strata and outcrops]
```

### Local geomorphic evolution and outcrop exposure

Once a fixed cell is subdivided into a `LocalChunk`, `Derivia::Geo::EvolveLandscape`
can relax local topography over short geomorphic intervals $\Delta t$ (Myr) on
the closed subcell domain without altering planetary parcel totals. Each subcell
$q$ tracks a bedrock datum elevation $b_q$ (initialized at $z_q - H_q = -12000\;\text{m}$),
updated by differential uplift $U_q$ ($\text{m}\,\text{Myr}^{-1}$) before each
substep:

$$
b_q(t+\Delta t)=b_q(t)+U_q\Delta t,\qquad z_q=b_q+H_q .
$$

On multi-plate chunks, $U_q$ uplifts the higher dominant plate uniformly; on
single-plate chunks it imposes a symmetric radial dome across the cell. The
exposed top stratum $\mathbf m_{q,\text{top}}$ defines an effective density
$\rho_q$ ($\text{kg}\,\text{m}^{-3}$) and mass-weighted lithological
erodibility $E_q$ from the channel multipliers $\mathbf e=(e_{\text{UCC}},e_{\text{LCC}},e_{\text{NMORB}})$:

$$
\rho_q=\frac{\mathbf m_{q,\text{top}}\cdot\mathbf 1}{\mathbf m_{q,\text{top}}\cdot(1/2700,1/2900,1/3000)},\qquad
E_q=\frac{\mathbf m_{q,\text{top}}\cdot\mathbf e}{\mathbf m_{q,\text{top}}\cdot\mathbf 1} .
$$

For hillslope diffusivity $D_{\text{km}^2/\text{Myr}}$ across cardinal neighbor
edges of distance $d_{ab}$ (m) and effective contact width $w_{ab}$ (m), plus D8
steepest-descent drainage area $A_{\text{drain},q}$ ($\text{m}^2$) and
stream-power rate $K_{\text{Myr}^{-1}}$, proposed outgoing transfers from
donor $q$ to receiver $p$ are

$$
M_{\text{diff},ab}=10^6 D_{\text{km}^2/\text{Myr}}
\frac{|z_a-z_b|}{d_{ab}} w_{ab} E_{\text{donor}} \rho_{\text{donor}}\Delta t,
\qquad
\Delta h_{\text{fluv},q}=\min\!\left(
-\Delta z\left(e^{-K_{\text{Myr}^{-1}}E_q\Delta t\sqrt{A_{\text{drain},q}}/d_{qp}}-1\right),\,
c_{\max}E_q\Delta t,\,
0.25\Delta z,\,
H_q
\right).
$$

Total withdrawals per donor subcell are capped at $15\%$ of available crustal
mass per substep and withdrawn top-down using the exact residual-preserving
element and mixture split used in the planetary ledger. Removing an upper cap
layer strips burial depth to zero on underlying strata (`newlyExposedOutcrop`)
and flips buried differentiated layers to surface outcrops. The solver assumes
closed local boundaries (mass redistributed only within the chunk) and rejects
non-positive `dtMyr`, non-positive `erodibility` or subcell steps outside
$[0,10000]$.

```mermaid
flowchart LR
  A[LocalChunk subcells] --> B[Bedrock uplift b_q]
  B --> C[Top lithology density & erodibility]
  C --> D[4-neighbor hillslope & D8 stream power]
  D --> E[Top-down donor withdrawal]
  E --> F[Deposit downstream & recompute depths]
  F --> G[Verify chunk mass & element balance]
  G -->|Next substep| B
  G -->|Finished| H[Updated relief, drainage & outcrops]
```

## 10. Planetary geodynamics, isostasy, climate and Priority-Flood hydrology

### Mantle plumes and geomagnetic polarity reversals

`Derivia::Geo::MagneticPolarity` generates a deterministic polarity sequence
$\sigma(t)\in\{+1,-1\}$ from exponentially distributed chron durations of
mean $\tau_{\text{chron}}$ (Myr). `Derivia::Geo::MantlePlumes` places fixed
hotspots $\mathbf q_p\in S^2$ in the deep mantle reference frame; rotating
lithospheric parcels $\mathbf n_i$ within cutoff $2.5\,\theta_0$ undergo
mantle-to-melt extraction with Gaussian footprint $\exp(-(\theta_{ip}/\theta_0)^2)$
while conserving all 3 rock channels and 73 elements through the ledger.

### Airy isostasy, GDH1 thermal subsidence and glacio-eustatic sea level

In `Derivia::Geo::ComputeSurface`, each remapped fixed cell carries crustal
thickness $H_i$ ($\text{m}$), effective crustal density $\rho_{c,i}$
($\text{kg}\,\text{m}^{-3}$), NMORB mass fraction $f_{\text{oc},i}\in[0,1]$
and mass-weighted crustal age $t_i$ ($\text{Myr}$). Water-loaded oceanic
thermal subsidence follows Stein and Stein (1992) GDH1 plate cooling [14]:

$$
\Delta z_{\text{therm}}(t)=
f_{\text{oc}}\Delta d_{\infty}\left[
1-\frac{8}{\pi^2}\sum_{k=0}^{15}\frac{1}{(2k+1)^2}
\exp\!\left(-\frac{(2k+1)^2\pi^2\kappa t}{L^2}\right)
\right],\qquad
\lambda=\frac{\rho_m}{\rho_m-\rho_w}.
$$

With $\rho_m=3330\;\text{kg}\,\text{m}^{-3}$, $\rho_w=1030\;\text{kg}\,\text{m}^{-3}$,
$L=95\;\text{km}$, $\kappa=10^{-6}\;\text{m}^2\,\text{s}^{-1}$ and
$\Delta d_{\infty}=3151\;\text{m}$, unloaded bedrock elevation relative to
reference datum is

$$
z_{\text{air},i}=H_i\frac{\rho_m-\rho_{c,i}}{\rho_m}-z_{\text{ref}}
-\frac{\Delta z_{\text{therm},i}}{\lambda}.
$$

Given global water inventory $V_{\text{H}_2\text{O}}$ and continental glacial
ice volume $V_{\text{ice}}$ ($\rho_{\text{ice}}=917\;\text{kg}\,\text{m}^{-3}$),
sea level $z_{\text{SL}}$ ($\text{m}$) solves exact piecewise-linear volume
conservation over sorted $z_{\text{air},i}$ in $O(N\log N)$ time:

$$
V_{\text{ocean}}(z_{\text{SL}})=
\sum_{z_{\text{air},i}<z_{\text{SL}}} \lambda A_i(z_{\text{SL}}-z_{\text{air},i})
= V_{\text{H}_2\text{O}} - \frac{\rho_{\text{ice}}}{\rho_w}V_{\text{ice}}.
$$

### 3D atmospheric overturning, Ekman–geostrophic pressure, Stommel ocean gyres and thermal coupling

Baseline radiative equilibrium cools with latitude ($\sin^2\phi$) and subaerial
elevation ($0.0065\;^\circ\text{C}\,\text{m}^{-1}$). Starting from a McKenzie (1978)
[23] passive-margin-to-craton continental crust profile (`15.8–35.0 km`, with broad
coastal lowlands and continental shelves alongside cratonic interiors), a screened
Poisson solver $(1 - L_p^2\nabla^2)p_{\text{SL}} = p_{\text{target}}$ couples zonal
Hadley–Ferrel–Polar pressure belts to Rodwell & Hoskins (2001) [24] oceanic
subtropical anticyclones, continental thermal lows/winter highs, and orographic
Rossby troughs. Surface winds $\mathbf{u}_{\text{surf}}$ blend Ekman–geostrophic
balance on the rotating sphere with the 3-cell background overturning while
upper-tropospheric flow $\mathbf{u}_{\text{upper}}$ maintains balanced return
transport and vertical velocity $\omega_z$ ($\text{m}\,\text{s}^{-1}$,
ascending at the ITCZ and polar front, subsiding at subtropical highs and poles):

$$
\mathbf{u}_{\text{Ekman}} = \frac{-r\nabla p_{\text{SL}} + f\,\hat{\mathbf{r}}\times\nabla p_{\text{SL}}}{\rho_a(r^2 + f^2)},
\qquad
P(z) = p_{\text{SL}}\exp\!\left(-\frac{g M z}{R T_K}\right).
$$

On ocean cells ($h_i<0$), surface wind stress
$\boldsymbol{\tau}=\rho_{\text{air}}C_d|\mathbf{u}_{\text{surf}}|\mathbf{u}_{\text{surf}}$
enters Stokes' theorem around Voronoi edges to drive a barotropic Stommel (1948)
vorticity balance for ocean volume transport streamfunction $\Psi$ ($\text{Sv}=10^6\;\text{m}^3\,\text{s}^{-1}$)
with $\beta$-dominated interior Sverdrup balance and homogeneous $\Psi=0$ Dirichlet boundaries on all continental cells [19]:

$$
-\delta_S R\,\nabla^2\Psi - \cos\phi\,\partial_x\Psi
= -\frac{10^{-6} R^2}{2\Omega\rho_w}(\nabla\times\boldsymbol{\tau})_r,
\qquad
\mathbf{u}_{\text{ocean}}=\frac{10^6}{H_{\text{gyre}}}\,\hat{\mathbf{r}}\times\nabla\Psi.
$$

Oceanic currents advect sea-surface temperatures across open marine paths while
surface winds advect air temperature and subtropical subsidence adds adiabatic
warming, yielding thermal anomalies $\Delta T_i=T_i-T_{\text{rad},i}$ (warm
poleward western boundary currents, cool equatorward eastern boundary currents)
that feed directly into Clausius–Clapeyron moisture recharge. Over continental
cells, vegetated evapotranspiration recycles precipitated moisture back into the
airmass along advective pathways. Vertical motion
simultaneously modulates precipitation via `subsidenceDryness` to form subtropical
arid belts and humid convergence zones before equilibrating land ice $H_{\text{ice},i}$
and glacio-eustatic sea level. Two solver presets govern the scale transition:
`SurfaceParameters::GeologicalCoarse()` (`climateIterations = 12`, broader
$\delta_S/R=0.12$) for fast deep-time feedback, and `RegionalFine()`
(`climateIterations = 40`, $\delta_S/R=0.05$) for sharper boundary currents.
Depression filling uses the Barnes et al. (2014) Priority-Flood min-heap
seeded at ocean cells [17], yielding strictly acyclic `downstreamCell` drainage
so land runoff conservation matches $\sum_{\text{ocean}}Q_j=\sum_{\text{land}}A_i P_i$,
followed by three fluvial alluvial-plain grading passes that re-run Priority-Flood
after smoothing low-gradient high-discharge valleys to preserve continental lowlands.
`EvaluateHypsometry` summarizes the land/ocean bimodal elevation separation
for comparison with Earth ETOPO statistics [18].

```mermaid
flowchart LR
  A["Remapped ChunkIndex columns"] --> B["Airy isostasy + GDH1 subsidence"]
  B --> C["O(N log N) glacio-eustatic sea level"]
  C --> D["3-cell wind + Stommel ocean gyres"]
  D --> E["Coupled SST & air thermal advection"]
  E --> F["Orographic moisture, subsidence & land ice"]
  F --> G["Barnes 2014 Priority-Flood routing"]
```

## 11. Petrology, P-T metamorphism, drill cores and special surface processes

### Lithostatic pressure, geothermal P-T facies and mineral deposits

`Derivia::Geo::SampleCore` samples any `Subcell` stratigraphic column top-down
from zero burial depth down to `maxDepthMeters`, integrating exact overlying
rock load and conductive continental geotherm gradient $G$ ($^\circ\text{C}\,\text{km}^{-1}$):

$$
P_{\text{mid}}=\frac{g}{A_{iq}}\left(\sum_{\text{above}} m + \frac{m_{\text{interval}}}{2}\right)\times 10^{-9}\;\text{GPa},\qquad
T_{\text{mid}}=T_{\text{surf}}+G\frac{z_{\text{mid}}}{1000}\;^\circ\text{C}.
$$

`ClassifyFacies` maps $(T_{\text{mid}}, P_{\text{mid}})$ to standard metamorphic
facies (`Unmetamorphosed`, `Zeolite`, `Greenschist`, `Amphibolite`, `Granulite`,
`Blueschist`, `Eclogite`). Data-driven classification rules in
`Data/petrology.json` (parsed into `PetrologyCatalog` via
`Runtime::ParsePetrologyCatalog`, with built-in parity fallback
`DefaultPetrologyCatalog`) match priority-ordered `RockRule` and `DepositRule`
entries against channel fractions (UCC/LCC/NMORB), origin `Event::process`,
$(T_{\text{mid}}, P_{\text{mid}})$ stability fields, and multi-element
enrichment thresholds without mutating original layer budgets—naming rock units,
diagnostic mineral assemblages (`Quartz-Sulfide Hydrothermal Vein`, `Eclogite`,
`Granite`, `Basalt`, etc.), and economic metallogenic systems (`Porphyry Cu-Mo-Au`,
`Hydrothermal Cu-Zn Vein`, `Epithermal Au-Ag Vein`, `Volcanogenic Massive Sulfide`,
`Magmatic Ni-Cu-PGE`, `LCT Rare-Metal Pegmatite`, `IOCG & Uranium Vein`,
`Heavy-Mineral Placer`) with associated ore minerals.

### Carbonate reefs, aeolian saltation and crater excavation

`Derivia::Geo::EvaluateReefGrowth` evaluates shallow tropical marine carbonate
accretion (depth $\le 60\;\text{m}$, $20\;^\circ\text{C}<T<32\;^\circ\text{C}$),
while `ApplyAeolianTransport` redistributes arid dune strata downwind along
wind azimuth $\psi$ with strict channel and element conservation.
`ApplyImpactCrater` excavates a parabolic transient bowl $d(r)=d_{\max}(1-(r/R)^2)$
for $r<R$ and distributes $100\%$ of excavated packets across the outer ejecta
annulus proportional to $A_k(R/r_k)^3$.

## 12. Column-integrated 3D structure and Darcy-Kozeny-Carman karst

### Folds, faults, intrusions and Mohr-Coulomb slope collapse

`Derivia::Geo::ApplyFold` and `ApplyFault` deform `Subcell` bedrock datum
elevations perpendicular to strike $\theta_{\text{strike}}$ while preserving
every stratigraphic interval and drill-core continuity. `ApplyIntrusion`
intersects a 3D ellipsoidal body with each subcell column, splits any straddling
host stratum via residual-preserving mass partitioning, and inserts the
intrusive stratum at true burial depth. `ApplySlopeCollapse` relaxes
oversteepened scarps above $\tan\theta_{\max}$ top-down onto neighboring talus.

### Finite-volume Darcy groundwater and karst conduit breakthrough

`Derivia::Geo::EvolveAquifer` solves 2D horizontal finite-volume Darcy head
$\mathbf h$ ($\text{m}$) over 4-connected subcell transmissivities with
**Kozeny–Carman** permeability feedback:

$$
k_q(\phi_q)=\frac{d^2}{180}\frac{\phi_q^3}{(1-\phi_q)^2},\qquad
K_q=\frac{k_q\rho_w g}{\mu_w},\qquad
\frac{\Delta\phi_q}{\Delta t}=\frac{k_r}{\rho_{\text{carb}}}(C_{\text{eq}}-C_{\text{in}})f_{\text{carb}}\left(1+10^5|\mathbf q_q|\right).
$$

Undersaturated meteoric recharge dissolves carbonate rock along high-flux
pathways, nonlinearly boosting $k_q$, focusing flow into conduits
(`conduitBreakthrough` when $k_q/k_{q,0}\ge 5$), and precipitating spring
travertine where solute discharges at valley outlets.

```mermaid
flowchart LR
  A[Column-hosted 3D chunk] --> B[Kozeny-Carman permeability k(phi)]
  B --> C[Eigen SimplicialLDLT Darcy head h]
  C --> D[Solute advection & undersaturation C_eq - C]
  D --> E[Matrix dissolution & porosity growth d phi]
  E --> F[Flow focusing & spring travertine]
F -->|Next hydrogeologic step| B
```

## 13. Hierarchical low-poly terrain synthesis

`Derivia::Geo::MakeLowPolyParameters` and `BuildLowPolyTerrain` decouple
low-frequency planetary relief from high-frequency local geomorphology when
constructing watertight faceted terrain patches for a `LocalChunk`. From the
global `PlanetarySurface` solve, `MakeLowPolyParameters` extracts the parent
cell elevation $z_{\text{coarse},i}$ ($\text{m}$) and weighted least-squares
planetary gradient $(\nabla_e z,\nabla_n z)$ across its Voronoi neighbors. On
the fine `(resolution + 1) x (resolution + 1)` lattice $(e,n)$ ($\text{m}$),
interior vertices receive deterministic jitter bounded by `vertexJitterFraction <= 0.45`
while perimeter boundary vertices remain unjittered for seamless tile stitching:

$$
z(e,n) = z_{\text{coarse},i} + \nabla_e z\,e + \nabla_n z\,n
+ \alpha_{\text{detail}}\left(h_{\text{IDW}}(e,n)-\bar h_i\right)
+ r_{\text{litho}}(e,n)\,\eta_{\text{facet}}(e,n).
$$

Here $h_{\text{IDW}}(e,n)$ smoothly blends refined `Subcell` elevations around
the chunk's area-weighted mean $\bar h_i$, and $r_{\text{litho}}$ scales
coherent procedural micro-relief $\eta_{\text{facet}}(e,n)$ synthesized from
`Derivia::Math` multi-octave noise (`DomainWarp2D` + `Ridged2D` on crystalline
and hydrothermal outcrops, blended `Fbm2D` + `Worley2D` on mafic/breccia crust,
and smooth `Fbm2D` on sedimentary cover) guided by `SampleCore`.
Every triangle stores upward normal $\hat{\mathbf n}$, inclination slope
$\arccos(n_z)$ ($\text{rad}$), surficial lithology, metamorphic facies, and
water/ice/outcrop/plate-boundary tags, and `ExportLowPolyOBJ` emits indexed
Wavefront OBJ geometry.

```mermaid
flowchart LR
  S["Global PlanetarySurface cell & neighbors"] -->|Least-squares plane fit| P["Coarse datum & low-frequency slope"]
  C["LocalChunk subcells & strata"] -->|SampleCore & IDW relief| D["High-frequency outcrops & fault scarps"]
  P --> B["BuildLowPolyTerrain + D8 fluvial/coastal features"]
  D --> B
  B --> O["TerrainTriangle biomes, flora & ExportLowPolyOBJ"]
```

Fine-lattice D8 drainage routes precipitation across coastal and upland
vertices, carving river channels (`isRiver`), flagging knickpoint waterfalls
(`isWaterfall`) and alluvial fans (`isAlluvialFan`), distinguishing rocky
coastal cliffs (`isCoastalCliff`) from sandy beaches (`isBeach`), and assigning
biome classes, regolith `soilDepthMeters`, and canopy/shrub/grass/wetland
`FloraWeights`. `Derivia::Geo::BuildSubsurfaceMesh` consumes groundwater
breakthrough conduits from `EvolveAquifer` and mineralized strata from
`SampleCore` to emit 3D faceted karst caves and ore-body/vein geometry
exportable via `ExportSubsurfaceOBJ`.

## 14. Multi-era progression: symplectic orbits, biosphere, pre-computer civilization and 10-year equilibrium

```mermaid
flowchart LR
  G["Geological Era: ClimateCoupledErosion"] --> O["Symplectic OrbitalState (Yoshida 4th-order)"]
  O --> B["Biosphere Era: kyr operators, 12 biomes & pulses"]
  B --> C["Civilization Era: Dynamic steps (200 -> 2 yr), roads, war & ArtifactField"]
  C --> E["10-Year Equilibrium: 120 monthly coupled states & stability table"]
```

1. **Climate-coupled geological erosion & Goldschmidt geochemical provinces**:
   `Derivia::Geo::ClimateCoupledErosion` modulates local uplift denudation by
   `ComputeSurface` precipitation ratios and continental glacier cover while
   suppressing submarine erosion. When [geochemistry.json](../Data/geochemistry.json)
   populates extended Goldschmidt/Rollinson (1993) [20] partition coefficients,
   initial lithophile, chalcophile, siderophile, and basin-volatile provinces are
   synthesized from multi-octave spherical noise and balanced via conservative
   Sinkhorn–Knopp scaling before magma/fluid fractionation further concentrates ores.
2. **Symplectic orbital integration**: `Derivia::Geo::IntegrateOrbit` evolves
   heliocentric Keplerian motion with a 4th-order Forest–Ruth / Yoshida
   splitting scheme, folding exact bound orbital periods on multi-kyr jumps to
   preserve mechanical energy $E=\frac{1}{2}|\mathbf{v}|^2-\mu/|\mathbf{r}|$ and
   angular momentum $\mathbf{L}=\mathbf{r}\times\mathbf{v}$ without secular
   drift while supplying lunar tidal forcing and seasonal TOA insolation.
3. **Non-geological biosphere & Heimsath–alluvial soils**: `RunBiosphereEra` composes modular
   `BiosphereOperator` passes over $\text{kyr}$ intervals, coupling Milankovitch
   insolation ($I - 275\;\text{W}\,\text{m}^{-2}$ radiatively equilibrated reference),
   tropical monsoons, volcanic aerosol winters, biome soil-depth initialization,
   Heimsath (1997) [21] humped bedrock-to-soil production $\partial h/\partial t = P_0 e^{-\alpha h} + k_{\text{alluv}} - E$,
   alluvial floodplain deposition, and soil-carbon succession across 12 `BiomeClass` zones.
4. **Centralized multi-agent civilization, Fog of War, tech DAG & wildness**: `RunCivilizationEra`
   evaluates shrinking steps $\Delta t(p)=200\times 0.01^p\;\text{yr}$ ($200\;\text{yr}$
   down to $2\;\text{yr}$) culminating in the pre-computer industrial early
   1930s (`EarlyModern1930s`). Each polity operates as a centralized agent with
   per-faction Fog of War visibility (`agentExplored`), personality traits (`CivTraits`),
   hierarchical scale progression (`PolityScale`: `Tribe` $\to$ `Settlement` $\to$
   `CityState` $\to$ `Kingdom` $\to$ `Empire`), a prerequisite-checked technology DAG
   (`TechNodeSpec` in `civilization.json`), geographic/natural `NaturalDiscovery`
   milestones, trait-weighted land and maritime sea-hopping expansion capped by
   geographic habitability ($<72\%$ settled land), diplomatic state machines,
   diagnostic complementary `wildnessIndex` / `civilizationIndex` ($w_i + c_i = 1$),
   keyframed `CivHistoryFrame` snapshots, and `ArtifactFieldCell` maps for deferred binding.
5. **10-year equilibrium calibration, seasonal hydrology & re-solved circulation**:
   `RunEquilibriumWindow` steps 120 months coupling moisture-dependent lapse rates
   $\Gamma_i(m)\in[5.2,9.0]\times 10^{-3}\;^\circ\text{C}\,\text{m}^{-1}$, synoptic
   pressure/temperature variability, dynamic snowline $z_{\text{snow}}=\max(0,z_i+T_i/\Gamma_i)$,
   Hock (2003) [25] degree-day snowpack and glacier melt feeding groundwater baseflow
   and routed ephemeral rivers/dynamic depression lakes, and Eltahir–Bras (1996) [26]
   downwind evapotranspiration precipitation recycling. Monthly sea-level pressure and
   Ekman–geostrophic winds are re-solved each month with strengthened seasonal
   monsoon/Ekman wind-drift reversals, along with Year-10 monthly Stommel ocean gyres
   (baroclinic western/eastern boundary thermohaline meridional overturning, solved
   with `Eigen::BiCGSTAB` and SPD finite-volume `Eigen::ConjugateGradient` for
   pressure so L5 meshes stay fast) while preserving bounded year-9-to-year-10 drift
   (`maxYearToYearTempDriftC < 0.75 C`).
6. **Macro endorheic rift basins & climate-coupled deep-time erosion**: Initial
   continental thickness seeds five separated deep-interior Gaussian rift basins
   supporting macro endorheic depressions and seasonal playa lakes, while
   `Runtime::SessionOptions::climateCoupledErosion` (enabled automatically for
   `--eras`) refreshes coarse `Surface` precipitation and glacier coverage every
   `climateRefreshInterval` ticks to modulate `Geo::Process::Erosion` transfers
   while preserving exact global element conservation.
7. **4-tier civilization exploration (`ExplorationTier`)**: Per-faction Fog of
   War tracks `Unknown` (`0`), `Rumored` (`1`), `Surveyed` (`2`), and `Detailed`
   (`3`) tiers (`detailedCount`, `surveyedCount`, `rumoredCount`, global
   `maxExplorationTier`). Harsh terrain and deep ocean resist advancing beyond
   `Rumored` until prerequisite technologies (`navigation`, `aviation_1930s`) are
   discovered, friendly polities share `Rumored` hints, and maritime scouting runs
   over precomputed `coastalCells`.

## 15. Bridge layer: specimens, data registry, chunk persistence and ECS

- **Specimens & ore items** (`Specimen.hpp`): `ExtractSpecimen` binds sampled
  drill-core intervals to provenance chains, `OreGrade`, and 73-element ppm;
  `RefineOreItem` converts ore specimens into processable metallurgical items.
- **Unified registry** (`Registry.hpp`): `DataRegistry` loads and validates
  configuration, `compositions.json`, IGRF, `petrology.json`, `biomes.json`,
  `ecology.json`, `civilization.json`, and `items.json`, with JSON patch overrides
  (`MergeOverride`, `MergeBiomeOverride`, `MergeCivilizationOverride`) and
  runtime rule hooks (`RegisterBiomeRule`, `RegisterArchetypeRule`).
- **Decoupled mechanism DAGs & state machines** (`Mechanism.hpp`): multi-condition
  metric/tag evaluators (`ConditionSpec`), priority-ordered probabilistic finite
  state machines (`StateMachineSpec`), and Kahn topologically sorted task graphs
  (`MechanismGraph<StateT>`) allow ecological regimes, biome classification,
  civilization archetypes, tech/diplomacy transitions, and equilibrium probes to
  be modified or extended independently without coupling mechanism internals.
- **Hybrid chunk cache, seamless stitching & streaming** (`Persistence.hpp`, `Terrain.hpp`, `SubsurfaceMesh.hpp`):
  `ChunkStore` writes FNV-1a checksummed binary `LocalChunk` blobs alongside an
  append-only, spatially indexed binary delta log with compaction.
  `BuildSeamlessLowPolyTerrain` uses compact-support smoothstep IDW over
  `home + Neighbors(home)` and world-space 3D fBm so adjacent Voronoi edges match
  exactly; `BuildSeamlessSubsurfaceMesh` emits aligned cross-chunk karst/vein
  portal connectors (`boundaryPortalCount`). `StreamingChunkManager` provides an
  LRU-bounded chunk cache (`StreamRegion`, `LoadOrGet`), incremental delta rebuilds
  with revision bumps (`ApplyDeltaAndRebuild`), and deterministic deferred
  instantiation honoring `ArtifactCollected` deltas (`InstantiateChunkContent`).
- **Runtime ECS** (`WorldECS.hpp`): sparse-set entity/component storage and
  deterministic system scheduler kept inside `DeriviaRuntime` to preserve pure
  value semantics in `DeriviaGeo`.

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
12. [ESMF first-order conservative interpolation](https://earthsystemmodeling.org/docs/release/ESMF_8_4_1/ESMF_refdoc/node5.html). Overlap-based remapping.
13. [TempestRemap](https://github.com/ClimateGlobalChange/tempestremap). Separation of overlap geometry and mapping weights.
14. [Stein and Stein, 1992, A model for the global variation in oceanic depth and heat flow with lithospheric age](https://doi.org/10.1038/359123a0). GDH1 thermal subsidence.
15. [Smith and Barstad, 2004, A linear theory of orographic precipitation](https://doi.org/10.1175/1520-0469(2004)061<1377:ALTOOP>2.0.CO;2). Orographic condensation and rain shadows.
16. [Roe, 2005, Orographic precipitation](https://doi.org/10.1146/annurev.earth.33.092203.122541). Moisture advection–topography coupling.
17. [Barnes et al., 2014, Priority-Flood: An optimal depression-filling and watershed-labeling algorithm](https://doi.org/10.1016/j.cageo.2013.04.024). Acyclic global drainage routing.
18. [NOAA ETOPO 2022 Global Relief Model](https://www.ncei.noaa.gov/products/etopo-global-relief-model). Earth bimodal hypsometry reference.
19. [Stommel, 1948, The westward intensification of wind-driven ocean currents](https://doi.org/10.1029/TR029i002p00202). Barotropic ocean gyres and western boundary currents.
20. [Rollinson, 1993, Using Geochemical Data: Evaluation, Presentation, Interpretation](https://www.routledge.com/Using-Geochemical-Data-Evaluation-Presentation-Interpretation/Rollinson/p/book/9780582067011). Goldschmidt/partition geochemical modeling reference.
21. [Heimsath et al., 1997, The soil production function and landscape equilibrium](https://doi.org/10.1038/41056). Humped soil production law.
22. [Gill, 1980, Some simple solutions for heat-induced tropical circulation](https://doi.org/10.1002/qj.49710644905). Matsuno–Gill tropical thermal wind theory.
23. [McKenzie, 1978, Some remarks on the development of sedimentary basins](https://doi.org/10.1016/0012-821X(78)90071-7). Continental stretching and passive margin thinning.
24. [Rodwell and Hoskins, 2001, Subtropical anticyclones and summer monsoons](https://doi.org/10.1175/1520-0442(2001)014<3192:SAASM>2.0.CO;2). Land–sea subtropical pressure centers.
25. [Hock, 2003, Temperature index melt modelling in mountain areas](https://doi.org/10.1016/S0022-1694(03)00257-9). Degree-day snow and glacier ablation.
26. [Eltahir and Bras, 1996, Precipitation recycling](https://doi.org/10.1029/96RG01927). Continental evapotranspiration moisture feedback.
