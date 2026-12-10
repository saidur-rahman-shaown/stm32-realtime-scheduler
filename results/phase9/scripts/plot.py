"""Render the twelve Phase 9 figures from the reconstructed tables."""
from collections import defaultdict

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.lines import Line2D
import numpy as np

from analyze import OUT, read, POLICIES


STYLE = {
    "bg": ("#1b1b1b", "o", "-"),
    "ssa": ("#176295", "s", "--"),
    "ssb": ("#a84411", "^", "-."),
    "reservation": ("#176295", "D", "-"),
}
plt.rcParams.update({
    "font.family": "DejaVu Sans", "font.size": 9, "axes.spines.top": False,
    "axes.spines.right": False, "axes.labelsize": 9, "axes.titlesize": 10,
    "figure.titlesize": 12, "legend.frameon": False, "pdf.fonttype": 42,
    "svg.fonttype": "none", "axes.axisbelow": True,
})


def table(name):
    return read(OUT / "tables" / f"{name}.csv")


def num(row, key):
    return float(row[key]) if row.get(key) else float("nan")


def group(rows, key):
    grouped = defaultdict(list)
    for row in rows:
        grouped[row[key]].append(row)
    return grouped


def canvas(title, note, panels=1):
    fig, axes = plt.subplots(1, panels, figsize=(4.65 if panels == 1 else 3.13*panels, 3.75), squeeze=False)
    fig.suptitle(title, x=.025, y=.965, ha="left", weight="bold")
    fig.text(.025, .025, note, ha="left", fontsize=7, color="#383838")
    fig.subplots_adjust(top=.82, bottom=.20, left=.14 if panels == 1 else .105, right=.97, wspace=.40)
    for ax in axes[0]:
        ax.grid(axis="y", color=".87", linewidth=.65)
    return fig, axes[0]


def save(fig, number, name):
    for suffix in ("pdf", "svg", "png"):
        fig.savefig(OUT / "figures" / f"fig{number:02d}-{name}.{suffix}", dpi=400, facecolor="white")
    plt.close(fig)


def curve(ax, rows, xkey, ykey, xscale=1, yscale=1, legend=True):
    for policy, records in group(rows, "policy").items():
        records = sorted(records, key=lambda r: num(r, xkey))
        color, mark, line = STYLE[policy]
        ax.plot([num(r,xkey)*xscale for r in records], [num(r,ykey)*yscale for r in records],
                color=color, marker=mark, ls=line, ms=4, lw=1.35, label=POLICIES[policy])
    if legend:
        ax.legend(fontsize=7.5)


def labels(ax, x, y, log=False):
    ax.set(xlabel=x, ylabel=y)
    if log:
        ax.set_yscale("log")


def main():
    (OUT / "figures").mkdir(exist_ok=True)
    configs = table("configurations")
    def family(letter, view):
        return [row for row in configs if row["family"] == letter and row["view"] == view]

    a = family("A", "window")
    ap = family("A", "prefix")
    bp = family("B", "prefix")
    b = family("B", "window")
    d = family("D", "window")
    c = family("C", "window")
    fig, axes = canvas("Aperiodic response versus offered load",
                       "Common [0, 250 ms) prefix  |  10 runs per point  |  Completed jobs only", 2)
    for ax, key, name in zip(axes, ("response_us_mean_mean", "response_us_p99_mean"), ("Run mean", "Run p99")):
        curve(ax, ap, "nominal_offered", key, 100, .001, ax is axes[0])
        labels(ax, "Nominal offered CPU load (%)", f"{name} response (ms, log)", True)
    save(fig, 1, "latency-offered-load")

    fig, (ax,) = canvas("Aperiodic completion throughput",
                       "Common [0, 250 ms) prefix  |  10 runs per point  |  Thin dotted lines show ideal rates")
    curve(ax, ap, "nominal_offered", "completed_jobs_per_s_mean", 100, legend=False)
    x = np.linspace(0, 80, 161)
    for policy, points in group(a, "policy").items():
        ax.plot(x, np.minimum(x*5, num(points[0], "ideal_jobs_per_s")), color=STYLE[policy][0], alpha=.46, ls=":", lw=1)
    labels(ax, "Nominal offered CPU load (%)", "Completed jobs/s")
    ax.legend(fontsize=7.5)
    save(fig, 2, "throughput")

    fig, axes = canvas("Where offered jobs stand at cutoff",
                       "Common [0, 250 ms) prefix  |  10 runs per point  |  Ratios use all offered jobs", 3)
    for ax, key, label in zip(axes, ("completion_ratio_mean","rejected_ratio_mean","unfinished_ratio_mean"),
                              ("Completed (%)","Rejected (%)","Admitted, unfinished (%)")):
        curve(ax, ap, "nominal_offered", key, 100, 100, ax is axes[0])
        labels(ax, "Offered CPU load (%)", label)
        ax.set_ylim(-3,103)
    save(fig, 3, "job-outcomes")

    fig, axes = canvas("Periodic deadline misses and release drops",
                       "1,000 ms release window plus drain  |  10 runs per point", 2)
    for ax,key,label in zip(axes, ("all_capture_misses_mean","all_capture_release_drops_mean"), ("Misses per run","Drops per run")):
        curve(ax,b,"periodic_util",key,100,1,ax is axes[0])
        labels(ax,"Nominal periodic CPU utilization (%)",label)
    save(fig, 4, "periodic-failures")

    fig, axes = canvas("Aperiodic service under periodic pressure",
                       "Common [0, 250 ms) prefix  |  10 runs per point", 2)
    for ax, field, y, scale, log in zip(axes, ("response_us_mean_mean","completion_ratio_mean"),
                                      ("Mean run response (ms, log)","Completed / offered (%)"), (.001,100), (True,False)):
        curve(ax,bp,"periodic_util",field,100,scale,ax is axes[0])
        labels(ax,"Nominal periodic CPU utilization (%)",y,log)
    save(fig, 5, "periodic-pressure")

    fig, axes = canvas("Arrival model changes responsiveness and completion",
                       "Common [0, 250 ms) prefix  |  10 runs per point  |  Whiskers are 95% t intervals for Poisson run means", 2)
    cp = family("C", "prefix")
    modes = ("deterministic","poisson","burst")
    for i,(policy,records) in enumerate(sorted(group(cp,"policy").items())):
        color, mark, line = STYLE[policy]
        values = {row["arrival"]:row for row in records}
        for ax,metric,y,scale in zip(axes,("response_us_mean","completion_ratio"),
                                     ("Mean run response (ms, log)","Completed / offered (%)"),(.001,100)):
            for j,mode in enumerate(modes):
                row = values[mode]
                value, lo, hi = (num(row,metric+"_"+k)*scale for k in ("mean","lo","hi"))
                error = [[value-lo],[hi-value]] if np.isfinite(lo) else None
                ax.errorbar(j+(i-1)*.17,value,yerr=error,fmt=mark,color=color,capsize=3,ms=5,
                            label=POLICIES[policy] if j==0 else None)
            ax.set(xticks=range(3),xticklabels=["Deterministic","Poisson","Burst"])
            labels(ax,"Arrival model",y,ax is axes[0])
    axes[0].legend(fontsize=7.5)
    fig.subplots_adjust(left=.15)
    save(fig, 6, "arrival-models")

    poisson_window = int(next(r["window_us"] for r in c if r["arrival"] == "poisson"))//1000
    fig, axes = canvas("Poisson contrasts within the same seed",
                       f"Full [0, {poisson_window} ms) window  |  10 paired seeds  |  95% paired t intervals", 2)
    contrasts=table("poisson-contrasts")
    metrics=[("response_us_mean","Difference in mean response (ms)",.001),("completion_ratio","Difference in completion (pp)",100)]
    names={"ssa-bg":"A − Background","ssb-bg":"B − Background","ssb-ssa":"B − A"}
    for ax,(metric, label, scale) in zip(axes,metrics):
        selected=[r for r in contrasts if r["view"]=="window" and r["metric"]==metric]
        for i,r in enumerate(selected):
            mean,lo,hi=(num(r,k)*scale for k in ("mean","lo","hi"))
            ax.errorbar(mean,i,xerr=[[mean-lo],[hi-mean]],color="#176295",fmt="D",ms=5,capsize=3)
        ax.axvline(0,color=".4",ls=":",lw=1)
        ax.set(yticks=range(len(selected)),yticklabels=[names[r["contrast"]] for r in selected],xlabel=label)
        ax.tick_params(axis="y",labelsize=7)
    fig.subplots_adjust(left=.15,wspace=.56)
    save(fig,7,"paired-poisson")

    fig,axes=canvas("Reservation size and finite-window service",
                    "Full [0, 1,000 ms) window  |  10 runs per reservation  |  Period 10 ms",2)
    for ax,key,y,scale,log in zip(axes,("response_us_mean_mean","completion_ratio_mean"),
                                 ("Mean run response (ms, log)","Completed / offered (%)"),(.001,100),(True,False)):
        curve(ax,d,"reservation",key,100,scale,False)
        labels(ax,"Nominal server reservation (%)",y,log)
    save(fig,8,"reservation")

    fig,axes=canvas("Grant fragmentation and execution accounting",
                    "Reservation sweep, all capture including drain  |  10 runs per point  |  Fractions use telemetry counters",2)
    audit=table("server-grants")
    dg=group([r for r in audit if r["family"]=="D"],"reservation")
    keys=sorted(dg,key=float)
    x=[float(k)*100 for k in keys]
    def avg(key,scale=1):
        return [float(np.nanmean([num(row,key) for row in dg[k]]))*scale for k in keys]
    axes[0].plot(x,avg("grants_per_final_completion"),"-D",color="#176295",ms=4)
    labels(axes[0],"Nominal server reservation (%)","Grants / final completion")
    axes[1].plot(x,avg("charged_outside_sample_ratio",100),"-s",color="#176295",ms=4,label="Charge outside chunk samples")
    axes[1].plot(x,avg("scheduled_outside_charge_ratio",100),"--^",color="#a84411",ms=4,label="Scheduled-in outside charge")
    labels(axes[1],"Nominal server reservation (%)","Share of named denominator (%)")
    axes[1].legend(fontsize=7)
    save(fig,9,"grant-accounting")

    fig,(ax,)=canvas("Peak embedded storage occupancy",
                     "Whole capture including drain  |  All 550 runs, including 390 server audits")
    runs=[r for r in table("runs") if r["view"]=="window"]
    peak=[("Arrival trace",max(int(r["arrival_records"]) for r in runs),1000),
          ("Job metrics",max(int(r["metrics_peak"]) for r in runs),448),
          ("Server audit",max(int(r["audit_events"]) for r in audit),3072),
          ("Replenishment queue",max(int(r["replenishment_peak"]) for r in audit),16),
          ("Aperiodic FIFO",max(int(r["fifo_peak"]) for r in runs),64)]
    ax.barh(range(len(peak)),[100*v/c for _,v,c in peak],color=["#176295"]*4+["#a84411"],height=.58)
    ax.set(yticks=range(len(peak)),yticklabels=[k for k,_,_ in peak],xlim=(0,117),xlabel="Peak / capacity (%)")
    ax.invert_yaxis()
    for i,(_,v,c) in enumerate(peak):
        ax.text(100*v/c+1,i,f"{v:,}/{c:,}",va="center",fontsize=8)
    fig.subplots_adjust(left=.35)
    save(fig,10,"resources")

    fig,(ax,)=canvas("Periodic response: ideal and observed",
                     "500 ideally schedulable runs, 50 configurations  |  Completed jobs, including drain")
    periodic=[r for r in table("periodic-response") if r["ideal"]=="True"]
    maxes={}
    for r in periodic:
        key=(r["identifier"],r["task"],r["ideal_response_us"])
        maxes[key]=max(maxes.get(key,0),num(r,"scheduled_response_us_maximum")/1000)
    for task,marker,color in zip(("1","2","3"),("o","s","^"),("#1b1b1b","#176295","#a84411")):
        points=[(float(k[2])/1000,v) for k,v in maxes.items() if k[1]==task]
        ax.scatter(*zip(*points),marker=marker,facecolors="none",edgecolors=color,label=f"Task {task}",s=26)
    line=np.linspace(0,1.03*max(maxes.values()),50)
    ax.plot(line,line,":",color=".4",label="Equality",lw=1)
    labels(ax,"Ideal RTA bound (ms)","Observed max scheduled response (ms)")
    ax.legend(fontsize=7.5)
    save(fig,11,"periodic-rta")

    fig,(ax,)=canvas("Illustrative scheduling waveform",
                     "Schematic only  |  No archived source capture  |  No physical time scale")
    names=("CH1 · Task 1","CH2 · Arrivals","CH4 · Server selected","CH7 · Work chunks","CH3 · Task 2")
    pulses=[[(0,1),(5,6)],[(0,.14),(3,3.14)],[(1,2),(4,5),(6,7)],
            [(1.15,1.45),(1.52,1.85),(4.15,4.43),(4.5,4.85),(6.15,6.82)],[(2,4),(7,8)]]
    for row,spans in enumerate(pulses):
        level=len(pulses)-row
        xx, yy = [0],[level]
        for start,end in spans:
            xx.extend([start,start,end,end])
            yy.extend([level,level+.55,level+.55,level])
        xx.append(8.4)
        yy.append(level)
        ax.plot(xx,yy,color=STYLE[("bg","ssa","ssb","ssa","bg")[row]][0],lw=1.4)
    ax.set(xticks=[],yticks=[5.25,4.25,3.25,2.25,1.25],yticklabels=names,xlim=(-.08,8.4),xlabel="Event order →")
    ax.grid(False)
    fig.subplots_adjust(left=.37)
    save(fig,12,"illustrative-waveform")


if __name__ == "__main__":
    main()
