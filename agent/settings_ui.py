import json
import subprocess
import sys
import threading
import time
import tkinter as tk
from tkinter import ttk,messagebox,filedialog
from pathlib import Path
from .broker import read_settings,save_settings,atomic_text
from .core import normalize,ProviderError
from .secrets import default_root,save_key,read_key,secure_directory

def run():
    root=default_root();secure_directory(root)
    app=tk.Tk();app.title("狼筅拼音 · 小狼毫设置");app.geometry("820x780");app.minsize(760,740)
    style=ttk.Style();style.theme_use("vista");style.configure("TLabel",font=("Microsoft YaHei UI",10));style.configure("TButton",padding=6)
    frame=ttk.Frame(app,padding=22);frame.pack(fill="both",expand=True)
    ttk.Label(frame,text="狼筅拼音 · 小狼毫",font=("Microsoft YaHei UI",22,"bold")).pack(anchor="w")
    ttk.Label(frame,text="离线即时输入 · DeepSeek Flash 长句候选",foreground="#59636c").pack(anchor="w",pady=(2,14))
    tabs=ttk.Notebook(frame);tabs.pack(fill="both",expand=True)
    ai=ttk.Frame(tabs,padding=18);words=ttk.Frame(tabs,padding=18);tabs.add(ai,text="AI 与连接");tabs.add(words,text="个人词库")
    settings=read_settings(root)
    logs=ttk.Frame(tabs,padding=18);tabs.add(logs,text="选词记忆与日志")
    logging_enabled=tk.BooleanVar(value=settings["logging"])
    learning_enabled=tk.BooleanVar(value=settings["learning"])
    recompose_enabled=tk.BooleanVar(value=settings['recompose'])
    enabled=tk.BooleanVar(value=settings["enabled"]);continuation=tk.BooleanVar(value=settings["continuation"])
    adaptive=tk.BooleanVar(value=settings['adaptive_delay']);local_fast=tk.BooleanVar(value=settings['local_fast_path'])
    delay=tk.IntVar(value=settings["delay_ms"]);threshold=tk.IntVar(value=settings["min_chars"])
    ttk.Checkbutton(ai,text="启用 AI 候选（将当前拼音和匹配片段发给 DeepSeek）",variable=enabled).pack(anchor="w",pady=6)
    ttk.Checkbutton(ai,text="显示可选续写（单独标记，选中才会上屏）",variable=continuation).pack(anchor="w",pady=6)
    ttk.Checkbutton(ai,text="优先使用个人词库、置顶词和多次确认的记忆，减少联网",variable=local_fast).pack(anchor="w",pady=4)
    ttk.Checkbutton(ai,text="默认延迟下，长句和混拼更早请求 AI",variable=adaptive).pack(anchor="w",pady=4)
    row=ttk.Frame(ai);row.pack(fill="x",pady=12)
    ttk.Label(row,text="停顿触发（毫秒）").pack(side="left");ttk.Spinbox(row,from_=200,to=2000,increment=50,textvariable=delay,width=7).pack(side="left",padx=8)
    ttk.Label(row,text="最少拼音字母").pack(side="left",padx=(20,0));ttk.Spinbox(row,from_=2,to=80,textvariable=threshold,width=5).pack(side="left",padx=8)
    ttk.Label(ai,text="模型：deepseek-flash / 非思考模式\n仅传送当前组合串与本地匹配词片段。不会读取剪贴板、\n应用正文或跨窗口历史；密码及私密输入范围不触发 AI。",justify="left").pack(anchor="w",pady=12)
    ttk.Label(ai,text="默认阈值 8 时，Rime 识别出至少 4 音节且含多个简拼的输入\n可从 4 字母起触发（如 wsygdsb）；其他阈值按设置的字母数触发。",justify="left",wraplength=620).pack(anchor="w",pady=6)
    ttk.Label(ai,text="更新 API 密钥（留空则保留；由当前 Windows 用户 DPAPI 保护）").pack(anchor="w")
    key=tk.StringVar();ttk.Entry(ai,textvariable=key,show="●").pack(fill="x",pady=8)
    status=tk.StringVar(value="尚未测试连接")
    def save():
        try:
            if key.get():save_key(key.get());key.set("")
            data={"enabled":enabled.get(),"continuation":continuation.get(),"delay_ms":delay.get(),"min_chars":threshold.get(),"logging":logging_enabled.get(),"learning":learning_enabled.get(),"recompose":recompose_enabled.get(),"adaptive_delay":adaptive.get(),"local_fast_path":local_fast.get()}
            save_settings(root,data);status.set("设置已保存；下一次组合生效")
        except Exception:messagebox.showerror("未保存","请检查延迟、阈值及密钥格式。")
    def start():
        python=Path(sys.executable).with_name("pythonw.exe")
        subprocess.Popen([str(python if python.exists() else sys.executable),str(Path(__file__).with_name("main.py")),"--serve"],creationflags=0x08000000)
        status.set("正在启动本地代理…")
    def test():
        status.set("正在测试模型与拼音校验…")
        def work():
            from .main import make_provider
            start_time=time.monotonic()
            try:
                result=make_provider().convert({"input":"langxian"})
                text="连接正常 · "+str(round((time.monotonic()-start_time)*1000))+" ms · "+" / ".join(x["text"] for x in result)
                if not result:text="连接成功，但本次结果未通过拼音校验；本地候选仍可用"
            except Exception:text="连接不可用：请检查密钥和网络；离线输入不受影响"
            app.after(0,lambda:status.set(text))
        threading.Thread(target=work,daemon=True).start()
    buttons=ttk.Frame(ai);buttons.pack(fill="x",pady=10)
    ttk.Button(buttons,text="保存设置",command=save).pack(side="left")
    ttk.Button(buttons,text="测试连接",command=test).pack(side="left",padx=8)
    ttk.Button(buttons,text="启动代理",command=start).pack(side="left")
    def diagnose():
        path=filedialog.asksaveasfilename(defaultextension='.json',initialfile='ime-diagnostics.json',filetypes=[('JSON','*.json')])
        if not path:return
        try:
            from .diagnostics import export
            export(root,path);status.set('诊断已导出：仅包含状态和计数，不含输入正文或密钥。')
        except Exception:status.set('诊断导出失败，请检查文件路径。')
    ttk.Button(buttons,text='导出诊断',command=diagnose).pack(side='left',padx=8)
    ttk.Label(ai,textvariable=status,wraplength=640,foreground="#176451").pack(anchor="w",pady=8)
    runtime=tk.StringVar();ttk.Label(ai,textvariable=runtime,wraplength=640,foreground="#59636c").pack(anchor="w",pady=4)
    def refresh_status():
        try:
            data=json.loads((root/"status.json").read_text("utf-8"));live=time.time()-data.get("updated_at",0)<4
            runtime.set(("代理运行中" if live else "代理未运行")+f" · 请求 {data.get('requests',0)} · 最近 {data.get('last_ms') or '—'} ms · {data.get('last_error') or '正常'}")
        except Exception:runtime.set("代理未运行；点击“启动代理”开启自动候选。")
        app.after(1500,refresh_status)
    refresh_status()
    tree=ttk.Treeview(words,columns=("py","text"),show="headings",height=10);tree.heading("py",text="拼音");tree.heading("text",text="词语");tree.pack(fill="both",expand=True)
    entries={}
    def load():
        entries.clear()
        try:
            for line in (root/"user.tsv").read_text("utf-8").splitlines():
                parts=line.split("\t")
                if len(parts)>=2:entries[(parts[0],parts[1])]=1000000
        except OSError:pass
        render()
    def render():
        tree.delete(*tree.get_children())
        for i,(py,word) in enumerate(sorted(entries)):tree.insert("", "end",iid=str(i),values=(py,word))
    def persist():
        atomic_text(root/"user.tsv","".join(f"{py}\t{word}\t1000000\n" for py,word in sorted(entries)));render()
    row=ttk.Frame(words);row.pack(fill="x",pady=10)
    py=tk.StringVar();word=tk.StringVar()
    ttk.Entry(row,textvariable=py,width=25).pack(side="left");ttk.Entry(row,textvariable=word,width=25).pack(side="left",padx=8)
    def add():
        code=normalize(py.get());text=word.get().strip()
        if not code or not 0<len(text)<=60 or any(ord(c)<32 for c in text):messagebox.showerror("词条无效","左侧输入拼音，右侧输入中文词语。每词最多60字。");return
        entries[(code,text)]=1000000;persist();py.set("");word.set("")
    ttk.Button(row,text="添加",command=add).pack(side="left")
    def delete():
        for selected in tree.selection():entries.pop(tuple(tree.item(selected,"values")),None)
        persist()
    def import_words():
        path=filedialog.askopenfilename(filetypes=[("TSV 词库","*.tsv")])
        if not path:return
        try:
            if Path(path).stat().st_size>512000:raise ValueError()
            for line in Path(path).read_text("utf-8-sig").splitlines()[:5000]:
                cols=line.split("\t")
                if len(cols)>=2:
                    code=normalize(cols[0]);text=cols[1].strip()
                    if code and 0<len(text)<=60 and not any(ord(c)<32 for c in text):entries[(code,text)]=1000000
            persist()
        except Exception:messagebox.showerror("导入失败","请使用 UTF-8 TSV：拼音、中文，每行一词；文件不超过500KB。")
    buttons=ttk.Frame(words);buttons.pack(fill="x")
    ttk.Button(buttons,text="删除选中词",command=delete).pack(side="left")
    ttk.Button(buttons,text="导入 TSV",command=import_words).pack(side="left",padx=8)
    ttk.Label(words,text="词条保存后，下次组合生效。字典可验证的完整拼音自动支持首字母和混拼；ü、v、u: 等价。",wraplength=620).pack(anchor="w",pady=10)
    load()
    memory_tab=ttk.Frame(tabs,padding=18);tabs.add(memory_tab,text="记忆管理")
    ttk.Label(memory_tab,text="手动置顶 → 最近确认 → 历史频次。数字键、鼠标主动选词立即纠正；\n普通空格首选暂记 5 分钟，重复确认后保留。右键候选可置顶、忘记。",justify="left").pack(anchor="w",pady=8)
    query=tk.StringVar();ttk.Entry(memory_tab,textvariable=query).pack(fill="x",pady=6)
    memory_tree=ttk.Treeview(memory_tab,columns=("input","text","priority","count"),show="headings",height=13)
    for column,title,width in (("input","拼音",220),("text","词句",260),("priority","优先级",100),("count","选择次数",70)):
        memory_tree.heading(column,text=title);memory_tree.column(column,width=width)
    memory_tree.pack(fill="both",expand=True)
    memory_status=tk.StringVar();memory_rows=[]
    def refresh_memories():
        from .preferences import read_memories
        try:
            memory_rows[:]=read_memories(root);memory_tree.delete(*memory_tree.get_children())
            needle=query.get().strip().lower()
            for index,(raw,text,count,reading,last,priority) in enumerate(memory_rows):
                if not needle or needle in raw or needle in text:
                    memory_tree.insert("","end",iid=str(index),values=(raw,text,("历史","最近选择","置顶")[priority],count))
            memory_status.set(f"共 {len(memory_rows)} 条记忆；更改在下一次组合生效。")
        except Exception:memory_status.set("暂时无法读取记忆，请稍后刷新。")
    def edit_memory(action):
        from .preferences import request_memory_action
        try:
            if action=='undo':request_memory_action(root,'undo','','')
            for selected in memory_tree.selection():
                if action=='undo':break
                raw,text,*_=memory_rows[int(selected)];request_memory_action(root,action,raw,text)
            memory_status.set("已提交更改，正在等待代理处理…");app.after(800,refresh_memories)
        except Exception:memory_status.set("更改未提交，请稍后重试。")
    query.trace_add("write",lambda *_:refresh_memories())
    buttons=ttk.Frame(memory_tab);buttons.pack(fill="x",pady=10)
    for title,action in (("撤销上次学习","undo"),("置顶选中词","pin"),("取消置顶","unpin"),("忘记选中词","forget")):
        ttk.Button(buttons,text=title,command=lambda a=action:edit_memory(a)).pack(side="left",padx=(0,6))
    ttk.Button(buttons,text="刷新",command=refresh_memories).pack(side="left")
    ttk.Label(memory_tab,textvariable=memory_status,wraplength=660).pack(anchor="w",pady=8)
    refresh_memories()
    ttk.Checkbutton(logs,text="记住明确选中的中文候选，最近纠正优先",variable=learning_enabled).pack(anchor="w",pady=8)
    ttk.Checkbutton(logs,text="学习连续拼接和删字修正（仅本输入法刚上屏的短片段，本地处理）",variable=recompose_enabled).pack(anchor="w",pady=8)
    ttk.Checkbutton(logs,text="记录本输入法的打字过程（仅保存在本机）",variable=logging_enabled).pack(anchor="w",pady=8)
    ttk.Label(logs,text="日志记录时间、原始输入、候选、实际选择、来源、位置及事件 ID。\n记忆与日志开关独立；回车输出字母、取消或未选建议不学习。\n记忆重启后保留，最多 1 万组偏好；拼写仅容错 in/ing。\n密码及私密输入范围不记录、不学习；只保存本机，不自动上传。\n原始日志保留 7 天，每文件 2 MiB，最多 4 个文件。",justify="left",wraplength=620).pack(anchor="w",pady=12)
    ttk.Label(logs,text=str(root/"logs"/"activity.jsonl"),wraplength=620).pack(anchor="w",pady=8)
    ttk.Button(logs,text="保存记忆与日志设置",command=save).pack(anchor="w",pady=8)
    def clear_memory():
        if not messagebox.askyesno("清空选词记忆","删除所有选词偏好？原始日志保留，可单独清空。 "):return
        atomic_text(root/"clear-memory.signal","");start()
        status.set("已提交清空记忆请求")
    def export():
        path=filedialog.asksaveasfilename(defaultextension=".csv",filetypes=[("CSV 分析表","*.csv"),("JSONL 原始记录","*.jsonl")])
        if not path:return
        try:
            from .preferences import export_logs
            count=export_logs(root,path);messagebox.showinfo("导出完成",f"已导出 {count} 条现有本地记录。")
        except Exception:messagebox.showerror("导出失败","请使用 CSV 或 JSONL，并检查文件是否被其他程序占用。")
    row=ttk.Frame(logs);row.pack(anchor="w",pady=8)
    ttk.Button(row,text="清空选词记忆",command=clear_memory).pack(side="left")
    ttk.Button(row,text="导出日志 CSV / JSONL",command=export).pack(side="left",padx=8)
    def clear_logs():
        if not messagebox.askyesno("清空输入日志","删除本地输入日志及尚未写入的日志事件？"):return
        atomic_text(root/"clear-logs.signal","")
        start()
        messagebox.showinfo("清空请求已提交","代理将清除现有日志。若保持记录开启，后续输入会生成新日志。")
    ttk.Button(logs,text="清空输入日志",command=clear_logs).pack(anchor="w",pady=8)
    ttk.Label(frame,text="1–6 选词 · 空格确认 · 回车输出字母 · PgUp/PgDn 翻页 · Esc 取消",foreground="#59636c").pack(anchor="w",pady=(14,0))
    app.mainloop()
