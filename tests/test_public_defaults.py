import json
import configparser
from agent.broker import read_settings, save_settings, Broker

FLAGS = ("enabled", "learning", "logging", "recompose", "continuation")

def test_fresh_profile_is_offline_and_not_logged(tmp_path):
    assert not any(read_settings(tmp_path)[k] for k in FLAGS)
    save_settings(tmp_path, {})
    cfg=configparser.ConfigParser()
    cfg.read(tmp_path/"settings.ini",encoding="utf8")
    assert not any(cfg.getboolean(x,"enabled") for x in ("ai","learning","logging"))
    assert not cfg.getboolean("learning","recompose")

def test_malformed_and_partial_settings_fail_closed(tmp_path):
    for bad in ({"enabled":True,"logging":True,"min_chars":None}, {"enabled":"true"}, [], None):
        (tmp_path/"settings.json").write_text(json.dumps(bad),encoding="utf8")
        assert not any(read_settings(tmp_path)[k] for k in FLAGS)
    save_settings(tmp_path, {"enabled":True})
    s=read_settings(tmp_path)
    assert s["enabled"] and not any(s[k] for k in FLAGS[1:])

def test_without_opt_in_does_not_submit_requests(tmp_path):
    class Fake:
        calls=0
        def convert(self,*args,**kwargs):
            self.calls+=1
            return []
    p=Fake()
    b=Broker(tmp_path,p)
    try:
        (b.ipc/("a"*32+".req")).write_text(json.dumps(dict(id="1",context_id="2",input="jintianqubwg")),encoding="utf8")
        b.tick()
    finally:
        b.close()
    assert not p.calls
