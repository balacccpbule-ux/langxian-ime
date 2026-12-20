import json
import tempfile
import threading
import time
import unittest
from pathlib import Path
from agent.broker import Broker
from agent.core import ProviderError

class FakeProvider:
    def __init__(self): self.calls=[];self.wait=None;self.fail=False
    def convert(self,request,continuation=False):
        self.calls.append(request.copy())
        if self.wait: self.wait.wait(1)
        if self.fail: raise ProviderError("network_unavailable")
        return [{"kind":"AI","text":"狼筅"}]

class BrokerTests(unittest.TestCase):
    def test_worker_observes_cancel_when_input_removed(self):
        started=threading.Event();observed=[]
        def work(request,continuation=False):
            started.set()
            for _ in range(100):
                if request.get('_cancelled',lambda:False)():observed.append(True);break
                time.sleep(.005)
            return []
        self.provider.convert=work
        path=self.write();self.broker.tick();self.assertTrue(started.wait(1));path.unlink();self.drive(6)
        self.assertTrue(observed)
    def test_disabling_ai_cancels_active_job_without_publication(self):
        settings={'enabled':True,'min_chars':8};self.broker.settings=lambda:settings
        self.provider.wait=threading.Event();self.write();self.broker.tick();time.sleep(.02)
        settings['enabled']=False;self.broker.tick()
        self.assertTrue(self.provider.calls[0]['_cancelled']())
        self.provider.wait.set();self.drive()
        self.assertFalse((self.ipc/('a'*32+'.res')).exists())
    def test_busy_response_is_retried_without_repeating_network(self):
        from unittest.mock import patch
        from agent.broker import atomic_text
        def busy(path,text):
            if path.suffix=='.res':raise PermissionError('busy')
            return atomic_text(path,text)
        self.write()
        with patch('agent.broker.atomic_text',side_effect=busy):self.drive(8)
        self.drive();self.assertEqual(len(self.provider.calls),1)
        self.assertTrue((self.ipc/('a'*32+'.res')).exists())
    def test_new_input_uses_spare_worker_before_old_input_finishes(self):
        self.provider.wait=threading.Event();self.write('old');self.broker.tick();time.sleep(.03)
        self.write('new',text='youdianyisia');self.broker.tick();time.sleep(.03)
        self.assertEqual(len(self.provider.calls),2)
        self.provider.wait.set();self.drive()
        self.assertTrue((self.ipc/('a'*32+'.res')).read_text().startswith('new\n'))
    def test_identical_inflight_request_is_shared_with_latest_id(self):
        self.provider.wait=threading.Event();self.write('A');self.broker.tick();time.sleep(.03)
        self.write('B');self.broker.tick();self.provider.wait.set();self.drive()
        self.assertEqual(len(self.provider.calls),1)
        self.assertTrue((self.ipc/('a'*32+'.res')).read_text().startswith('B\n'))
    def test_changed_hints_do_not_reuse_cached_answer(self):
        self.write('A');self.drive()
        p=self.write('B');data=json.loads(p.read_text());data['local_candidates']=['主会话'];p.write_text(json.dumps(data))
        self.drive();self.assertEqual(len(self.provider.calls),2)
    def test_newest_pending_requests_start_first_with_bounded_workers(self):
        self.provider.wait=threading.Event()
        self.write('old',instance='b'*32,text='oldinput');time.sleep(.02)
        self.write('middle',instance='c'*32,text='middleinput');time.sleep(.02)
        self.write('new',instance='d'*32,text='newinput')
        self.broker.tick();time.sleep(.04)
        self.assertEqual({r['id'] for r in self.provider.calls},{'new','middle'})
        self.provider.wait.set();self.drive()
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.root=Path(self.temp.name)
        self.ipc=self.root/"ipc";self.ipc.mkdir()
        self.provider=FakeProvider()
        self.broker=Broker(self.root,self.provider,settings=lambda:{"enabled":True,"min_chars":8,"continuation":False})
    def tearDown(self): self.broker.close();self.temp.cleanup()
    def write(self,id="1",context="document-A",instance="a"*32,text="langxian"):
        p=self.ipc/(instance+".req")
        p.write_text(json.dumps({"id":id,"context_id":context,"input":text,"local_candidates":[]}),encoding="utf-8")
        return p
    def drive(self,n=25):
        for _ in range(n): self.broker.tick();time.sleep(.01)
    def test_result_protocol(self):
        self.write();self.drive()
        out=self.ipc/("a"*32+".res")
        self.assertTrue(out.exists())
        self.assertEqual(out.read_text(encoding="utf-8"),"1\nAI\t狼筅\n")
    def test_cancel_discards_late_result(self):
        self.provider.wait=threading.Event();p=self.write();self.broker.tick();time.sleep(.03)
        p.unlink();self.provider.wait.set();self.drive()
        self.assertFalse((self.ipc/("a"*32+".res")).exists())
    def test_out_of_order_only_latest_id(self):
        self.provider.wait=threading.Event();self.write("A");self.broker.tick();time.sleep(.03)
        self.write("B",text="langxianlangxian");self.provider.wait.set();self.drive()
        out=(self.ipc/("a"*32+".res")).read_text(encoding="utf-8")
        self.assertTrue(out.startswith("B\n"))
    def test_cache_is_scoped_to_context(self):
        self.write("A");self.drive();self.write("B");self.drive()
        self.assertEqual(len(self.provider.calls),1)
        self.write("C",context="document-B");self.drive()
        self.assertEqual(len(self.provider.calls),2)
    def test_error_does_not_create_candidates(self):
        self.provider.fail=True;self.write();self.drive()
        self.assertEqual((self.ipc/("a"*32+".res")).read_text('utf-8'),'1\nSTATUS\tnetwork_unavailable\n')
    def test_size_invalid_protocol_and_sensitive_are_rejected(self):
        p=self.write();p.write_text("x"*17000);self.drive(2)
        self.assertEqual(len(self.provider.calls),0)
        p=self.write();data=json.loads(p.read_text());data["sensitive"]=True;p.write_text(json.dumps(data));self.drive(2)
        self.assertEqual(len(self.provider.calls),0)
    def test_disabled_sends_nothing(self):
        self.broker.close();self.broker=Broker(self.root,self.provider,settings=lambda:{"enabled":False})
        self.write();self.drive(2);self.assertEqual(self.provider.calls,[])
    def test_existing_default_threshold_accepts_multiple_abbreviated_syllables(self):
        p=self.write(text="wsygdsb");data=json.loads(p.read_text());data.update(input_syllables=7,abbreviated_syllables=7);p.write_text(json.dumps(data))
        self.drive();self.assertEqual(len(self.provider.calls),1)
    def test_short_unconfirmed_input_is_not_sent(self):
        for raw in ("w","ws","wsygdsb"):
            self.write(text=raw);self.drive(2)
        self.assertEqual(self.provider.calls,[])
