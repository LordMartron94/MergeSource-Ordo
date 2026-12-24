# Ordo

Ordo puts the numbered nodes of a caller's graph into an order, and says why each other node was left out. It also
chooses which of a caller's numbered items to take.

## Language

**Node**:
One thing to be ordered, known to Ordo only by its number. Its meaning stays with the caller.
_Avoid_: Vertex, task, pass

**Edge**:
A statement that one **Node** comes before another. It requires, orders or prefers.
_Avoid_: Dependency (which only fits a requires edge)

**Requires edge**:
An **Edge** whose later **Node** needs the earlier one: it is **Blocked** with it and makes it **Needed**.

**Orders edge**:
An **Edge** that always holds between ordered **Nodes**, so it can close a **Cycle**. It neither blocks nor needs.

**Preferred edge**:
An **Edge** kept if possible and **Dropped** when it would close a cycle.
_Avoid_: Optional dependency, soft edge

**Dropped**:
Said of a **Preferred edge** that would have closed a cycle.

**Priority**:
A number by which the higher goes first: among ready **Nodes**, or among **Preferred edges** being tried.

**Needed**:
Said of a **Node** that is wanted, or that a needed **Node** requires, directly or not.

**Unavailable**:
Said of a **Node** the caller marks as unable to run.

**Tangle**:
A largest set of **Nodes** that lead to one another over requires and orders **Edges**.

**Cycle**:
One closed path through a **Tangle**. Each **Tangle** is reported with one.

**Blocked**:
Said of a **Node** that requires, directly or not, an **Unavailable** **Node** or one in a **Tangle**.

**Cause**:
The **Unavailable** or tangled **Node** that a left-out **Node** is blamed on.

**Accepted edge**:
An **Edge** that joins two ordered **Nodes** and is not **Dropped**. The order respects every one.
_Avoid_: Kept edge, active edge

**Level**:
The length of the longest chain of **Accepted edges** leading to a **Node**.
_Avoid_: Depth, rank, layer

**Successor**:
A **Node** that an **Accepted edge** leads to from another, its predecessor.

**Needs**:
The **Nodes** a given **Node** requires, directly or not, itself included.

**Dependents**:
The **Nodes** that require a given **Node**, directly or not, itself included.

## Solving

**Item**:
One thing to be chosen or not, known to Ordo only by its number.
_Avoid_: Variable, package

**Constraint**:
A rule about which **Items** are chosen together.
_Avoid_: Clause, requirement (which is only one use of a constraint)

**Wish**:
Something the caller would like: an **Item** chosen or left out, or a **Constraint** kept. **Wishes** are ranked.
_Avoid_: Preference (which **Selection** uses for traits), soft constraint

**Breakable**:
Said of a **Constraint** that a **Wish** names: the only kind that may not hold in the answer.

**Conflict**:
**Constraints** and **Wishes** that cannot all hold: why a **Wish** was refused, or why a problem is impossible.
_Avoid_: Core, explanation; and for one dead end of the search, which counts a **Step**

**Reduced**:
Said of a **Conflict** that stops clashing when any one member is dropped.
_Avoid_: Minimal (there may be a smaller **Conflict** with other members)

**Step**:
One dead end a search runs into and learns from; what a step limit counts.

## Selection

**Candidate**:
One of a list to choose from, known to Ordo by its number, its **Traits** and its metrics.
_Avoid_: Option, provider

**Trait**:
A yes-or-no property of a **Candidate**, known to Ordo only by its number. It can be required or preferred.
_Avoid_: Capability, feature, flag

**Metric**:
A quantity of a **Candidate** that can have a minimum.

**Admissible**:
Said of a **Candidate** that has every required **Trait** and reaches every minimum. Only these are ranked.
_Avoid_: Eligible, valid

## Search

**Assembly**:
One filled set of places, each holding an **Item**, no **Item** twice.
_Avoid_: Team, build, combination

**Role**:
A number of places that the same **Items** may fill. Order within a **Role** means nothing.
_Avoid_: Slot, group

**Rule**:
A sum over the **Items** of an **Assembly** that every **Assembly** keeps within a range.
_Avoid_: Constraint (which is **Solving**'s)

**Measure**:
A number the caller computes for an **Assembly**.
_Avoid_: Score, **Metric** (which belongs to **Selection**)

**Objective**:
One rank of how **Assemblies** are ordered: a **Measure**, a direction, and which values tie.

**Band**:
A fixed range of values of a **Measure** that tie under an **Objective**.
