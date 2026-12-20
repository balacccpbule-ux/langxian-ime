import json
import tempfile
import unittest
import urllib.error
from pathlib import Path
from agent.core import normalize, Lexicon, parse_candidates, FlashProvider, ProviderError

class AgentTests(unittest.TestCase):
    def test_extra_choice_requires_real_word_difference_not_noise(self):
        from agent.core import lexical_alternatives
        extra=Path(self.temp.name)/'variants.tsv';extra.write_text('feiyu\t肥鱼\t1\nfeiyu\t飞鱼\t1000\njiancha\t检查\t1\nwoxiang\t我想\t1\nwoxiang\t我向\t1\nyijing\t已经\t1\nyijing\t一经\t1\n',encoding='utf-8');self.lexicon.add_file(extra)
        def choices(*texts):return [{'text':t,'kind':'AI'} for t in texts]
        self.assertEqual(len(lexical_alternatives(choices('大飞鱼真的好美味','大肥鱼真的好美味'),self.lexicon)),2)
        for a,b in [('这个苹果真的好吃','这个苹果真得好吃'),('请帮我把文件保存好','请帮我把问件报存好'),('请帮我检查一下','请帮我见查一下'),('我想去公园散步','我向去公园散步'),('工作已经完成了','工作一经完成了')]:
            self.assertEqual(len(lexical_alternatives(choices(a,b),self.lexicon)),1)
    def test_review_matrix_keeps_per_syllable_alignment(self):
        from agent.core import parse_review
        extra=Path(self.temp.name)/'matrix.tsv';extra.write_text('da\t大\t1\nfei\t肥\t1\nyu\t鱼\t1\n',encoding='utf-8');self.lexicon.add_file(extra)
        self.assertEqual(parse_review('{"alternatives":[["大","肥","鱼"]]}','dafeiyu',self.lexicon,('da','fei','yu')),[{'text':'大肥鱼','kind':'AI'}])
        self.assertEqual(parse_review('{"alternatives":[["大","鱼","肥"],["大","肥","鱼","鱼"]]}','dafeiyu',self.lexicon,('da','fei','yu')),[])
    def test_review_failure_keeps_valid_initial_candidate(self):
        extra=Path(self.temp.name)/'long.tsv';extra.write_text('jintiandegongzuowanchengle\t今天的工作完成了\t1\tjin tian de gong zuo wan cheng le\n',encoding='utf-8');self.lexicon.add_file(extra)
        calls=[]
        def send(payload,key):
            calls.append(payload)
            if len(calls)==2:raise TimeoutError('synthetic')
            return {'choices':[{'message':{'content':json.dumps({'candidates':['今天的工作完成了']})}}]}
        result=FlashProvider(lambda:'synthetic',self.lexicon,transport=send).convert({'input':'jintiandegongzuowanchengle'})
        self.assertEqual(result[0]['text'],'今天的工作完成了');self.assertEqual(len(calls),2)
    def test_sparse_mixed_sentence_retries_invalid_reading_and_keeps_two_natural_choices(self):
        extra=Path(self.temp.name)/'fish.tsv'
        extra.write_text('dafeiyuzhendehaomeiwei\t大肥鱼真的好美味\t1\tda fei yu zhen de hao mei wei\ndafeiyuzhendehaomeiwei\t大飞鱼真的好美味\t1\tda fei yu zhen de hao mei wei\nfeiyu\t肥鱼\t7\nfeiyu\t飞鱼\t100\n',encoding='utf-8');self.lexicon.add_file(extra)
        calls=[]
        def send(payload,key):
            calls.append(payload)
            words=['多了一个字'] if len(calls)==1 else ['大飞鱼真的好美味','大肥鱼真的好美味']
            return {'choices':[{'message':{'content':json.dumps({'candidates':words})}}]}
        result=FlashProvider(lambda:'synthetic',self.lexicon,transport=send).convert({'input':'dafeiyuzhendhaomeiwei'})
        self.assertEqual([r['text'] for r in result],['大飞鱼真的好美味','大肥鱼真的好美味']);self.assertEqual(len(calls),2)
    def test_grouped_decode_retains_each_phrase_and_uses_dictionary_options(self):
        extra=Path(self.temp.name)/'phrases.tsv'
        extra.write_text('woshiyige\t我是一个\t100\two shi yi ge\ndashuaibi\t大帅比\t100\tda shuai bi\n',encoding='utf-8')
        self.lexicon.add_file(extra);calls=[]
        def send(payload,key):
            calls.append(payload)
            return {'choices':[{'message':{'content':json.dumps({'chunks':['我是一个','大帅比']})}}]}
        result=FlashProvider(lambda:'synthetic',self.lexicon,transport=send).convert({'input':'wsygdsb'})
        self.assertEqual(result,[{'text':'我是一个大帅比','kind':'AI'}])
        data=json.loads(calls[0]['messages'][1]['content'])
        self.assertEqual(''.join(g.get('spelling',g.get('literal','')) for g in data['groups']),'wsygdsb')
    def test_complement_phrases_survive_frequent_abbreviation_nouns(self):
        extra=Path(self.temp.name)/'verbs.tsv'
        extra.write_text('daibiaochu\t代表处\t1000\tdai biao chu\ndabaicai\t大白菜\t900\tda bai cai\ndibaci\t第八次\t800\tdi ba ci\ndubocai\t赌博财\t700\tdu bo cai\ndabuchu\t打不出\t10\tda bu chu\n',encoding='utf-8')
        self.lexicon.add_file(extra)
        groups=self.lexicon.decoding_groups('dbc')
        self.assertIn('打不出',groups[0]['options'])
    def test_adverb_phrases_do_not_displace_action_complements(self):
        extra=Path(self.temp.name)/'adverbs.tsv'
        extra.write_text('doubucuo\t都不错\t99999\tdou bu cuo\ndabuchu\t打不出\t10\tda bu chu\n',encoding='utf-8')
        self.lexicon.add_file(extra)
        self.assertEqual(self.lexicon.complements['dbc'],[(10.0,'打不出')])
        self.assertTrue(self.lexicon.faithful('dbc','都不错'))
    def test_grouped_retry_stays_bounded_and_checks_each_chunk(self):
        extra=Path(self.temp.name)/'phrase-retry.tsv'
        extra.write_text('woshiyige\t我是一个\t100\two shi yi ge\ndashuaibi\t大帅比\t100\tda shuai bi\n',encoding='utf-8')
        self.lexicon.add_file(extra);calls=[]
        def send(payload,key):
            calls.append(payload)
            return {'choices':[{'message':{'content':json.dumps({'chunks':['我是一个','广东人'] if len(calls)==1 else ['我是一个','大帅比']})}}]}
        result=FlashProvider(lambda:'synthetic',self.lexicon,transport=send).convert({'input':'wsygdsb'})
        self.assertEqual(result[0]['text'],'我是一个大帅比');self.assertEqual(len(calls),2)
        self.assertEqual(calls[0]['temperature'],0)
        self.assertIn('rejected_chunks',json.loads(calls[1]['messages'][1]['content']))
    def test_group_work_is_bounded_and_preserves_original_letters(self):
        for raw in ('a'*240,'b'*240,'wwsmdbczhanluezhegeci','zmzhizuochuzuihaowanddoi'):
            groups=self.lexicon.decoding_groups(raw)
            self.assertLessEqual(len(groups),80)
            if groups:self.assertEqual(''.join(g.get('spelling',g.get('literal','')) for g in groups),raw)
    def test_grouping_preserves_whole_suffix_instead_of_stranding_last_character(self):
        extra=Path(self.temp.name)/'suffix.tsv'
        extra.write_text('zhegeju\t这个剧\t100\tzhe ge ju\nzhege\t这个\t100\tzhe ge\njuzi\t句子\t100\tju zi\n',encoding='utf-8')
        self.lexicon.add_file(extra)
        self.assertEqual([g['spelling'] for g in self.lexicon.decoding_groups('zhegejuzi')],['zhege','juzi'])
    def test_group_parser_rejects_changed_options_omissions_and_literal_expansion(self):
        from agent.core import parse_grouped
        groups=[{'spelling':'langxian','count':2,'options':['狼筅']},{'literal':'doi'}]
        self.assertEqual(parse_grouped('{"chunks":["狼筅","doi"]}','langxiandoi',self.lexicon,groups),[{'text':'狼筅doi','kind':'AI'}])
        for chunks in (['狼筅'],['狼筅','游戏'],['狼牙','doi'],['狼筅','doi','啊'],['狼筅','do i']):
            self.assertEqual(parse_grouped(json.dumps({'chunks':chunks}),'langxiandoi',self.lexicon,groups),[])
    def test_literal_grouping_preserves_all_input_and_does_not_change_valid_syllables(self):
        from agent.spelling import decoding_segments
        self.assertEqual(decoding_segments('zmzhizuochuzuihaowanddoi')[-2:],('d','doi'))
        for raw in ('zhanlue','woshiygdsb','shui','xuexi','woxiangqubwg','a'*240):
            self.assertEqual(''.join(decoding_segments(raw)),raw)
        self.assertEqual(decoding_segments('shui'),('shui',))
    def test_cancelled_mixed_request_never_retries(self):
        calls=[];cancelled=[False]
        def send(payload,key):
            calls.append(1);cancelled[0]=True
            return {'choices':[{'message':{'content':'{"candidates":[]}'}}]}
        p=FlashProvider(lambda:'synthetic-key',self.lexicon,transport=send)
        with self.assertRaisesRegex(ProviderError,'request_cancelled'):
            p.convert({'input':'wsygdsb','_cancelled':lambda:cancelled[0]})
        self.assertEqual(len(calls),1)
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.path = Path(self.temp.name)/"lexicon.tsv"
        self.path.write_text("langxian\t狼筅\t10\nlangya\t狼牙\t10\nbang\t棒\t1\nmingtian\t明天\t10\nqu\t去\t10\nbowuguan\t博物馆\t10\ncanguan\t参观\t10\nchongqing\t重庆\t10\nyinhang\t银行\t10\nyueqi\t乐器\t10\nzhangda\t长大\t10\nshishi\t事实\t10\nshishi\t实施\t10\nshishi\t实时\t10\n",encoding="utf-8")
        self.lexicon=Lexicon(self.path)
    def tearDown(self):
        self.temp.cleanup()
    def test_normalization(self):
        self.assertEqual(normalize("ＬÁＮＧ xiǎn"),"langxian")
        self.assertEqual(normalize("lǚ xing, lu:xing lvxing"),"lvxinglvxinglvxing")
        self.assertEqual(normalize("lang2 xian3"),"langxian")
        self.assertEqual(normalize("lang12xian"),"")
        self.assertEqual(normalize("a"*241),"")
    def test_fidelity_rejects_wrong_sound_and_unasked_extension(self):
        self.assertTrue(self.lexicon.faithful("langxian","狼筅"))
        self.assertFalse(self.lexicon.faithful("langxian","狼牙棒"))
        self.assertTrue(self.lexicon.faithful("mingtianqubowuguan","明天去博物馆。"))
        self.assertFalse(self.lexicon.faithful("mingtianqubowuguan","明天去博物馆参观"))
    def test_polyphones_and_ambiguity(self):
        for py,text in [("chongqingyinhang","重庆银行"),("yueqi","乐器"),("zhangda","长大"),("shishi","事实"),("shishi","实施"),("shishi","实时")]:
            self.assertTrue(self.lexicon.faithful(py,text))
        self.assertFalse(self.lexicon.faithful("zongguo","中国"))
        for raw in ("cq","chq","cqing"):
            self.assertTrue(self.lexicon.faithful(raw,"重庆"),raw)
        self.assertFalse(self.lexicon.faithful("chonq","重庆"))
    def test_nasal_correction_only(self):
        self.assertFalse(self.lexicon.faithful("langxiang", "狼筅"))
        self.assertFalse(self.lexicon.faithful("lanxiang", "狼筅"))
        self.assertTrue(self.lexicon.faithful("mintian", "明天"))
        self.assertFalse(self.lexicon.faithful("lanxia", "狼筅"))
        self.assertFalse(self.lexicon.faithful("mingtian", "明天去"))
    def test_only_in_ing_syllables_are_interchangeable(self):
        extra=Path(self.temp.name)/"nasal.tsv"
        extra.write_text("lan\t蓝\t10\nlang\t狼\t10\nxian\t先\t10\nxiang\t乡\t10\nchen\t陈\t10\ncheng\t城\t10\nyin\t音\t10\nying\t应\t10\nxin\t心\t10\nxing\t星\t10\nnanjing\t南京\t10\n",encoding="utf-8")
        self.lexicon.add_file(extra)
        for raw,text in (("lan","狼"),("lang","蓝"),("xian","乡"),("chen","城"),("cheng","陈")):
            self.assertFalse(self.lexicon.faithful(raw,text),(raw,text))
        for raw,text in (("yin","音"),("yin","应"),("ying","音"),("xin","心"),("xin","星"),("nanjin","南京"),("l","蓝"),("l","狼")):
            self.assertTrue(self.lexicon.faithful(raw,text),(raw,text))
    def test_lexicon_hints_are_programmatic(self):
        self.assertIn({"pinyin":"langxian","words":["狼筅"]},self.lexicon.hints("mingtianqubowuguanlangxian"))
    def test_umlaut_e_aliases_match_without_merging_u_and_v(self):
        extra=Path(self.temp.name)/"umlaut.tsv"
        extra.write_text("lve\t略\t10\tlve\nnve\t虐\t10\tnve\nzhanlve\t战略\t10\tzhan lve\nlv\t吕\t10\tlv\nnv\t女\t10\tnv\nlu\t路\t10\tlu\nnu\t怒\t10\tnu\n",encoding="utf-8")
        self.lexicon.add_file(extra)
        for raw,text in (("lue","略"),("lve","略"),("nue","虐"),("nve","虐"),("zhanlue","战略"),("zlue","战略")):
            with self.subTest(raw=raw):self.assertTrue(self.lexicon.faithful(raw,text))
        for raw,text in (("lu","吕"),("lv","路"),("nu","女"),("nv","怒"),("lue","虐")):
            with self.subTest(raw=raw,text=text):self.assertFalse(self.lexicon.faithful(raw,text))
        self.assertEqual(self.lexicon.pronunciation("zhanlue","战略"),("zhan","lve"))
        self.assertEqual(parse_candidates('{"candidates":["战略"]}',"zhanlue",self.lexicon),[{"text":"战略","kind":"AI"}])
    def test_full_initials_mixture_matches_every_syllable(self):
        extra=Path(self.temp.name)/"mixed.tsv"
        extra.write_text("wo\t我\t100\nshi\t是\t100\nyige\t一个\t100\ndashuaibi\t大帅比\t100\nxiang\t想\t100\nbeijing\t北京\t100\n",encoding="utf-8")
        self.lexicon.add_file(extra)
        for raw in ("wsygdsb","woshiygdsb","wsyigedashuaib"):
            self.assertTrue(self.lexicon.faithful(raw,"我是一个大帅比"),raw)
        self.assertTrue(self.lexicon.faithful("bwg","博物馆"))
        self.assertTrue(self.lexicon.faithful("wxiangqubeijin","我想去北京"))
        for raw,text in (("wsygdsb","我是一个帅比"),("wsygdsb","我是一个大帅比啊"),("wxygdsb","我是一个大帅比")):
            self.assertFalse(self.lexicon.faithful(raw,text),(raw,text))
        self.assertIn({"pinyin":"bwg","words":["博物馆"]},self.lexicon.hints("jintianqubwg"))
    def test_parse_deduplicates_and_filters(self):
        payload=json.dumps({"candidates":["狼牙棒","狼筅","狼筅"],"continuations":[]})
        self.assertEqual(parse_candidates(payload,"langxian",self.lexicon),[{"text":"狼筅","kind":"AI"}])
    def test_model_homophone_backup_does_not_repopulate_low_confidence_slots(self):
        payload=json.dumps({"candidates":["事实","实施","实时"]})
        self.assertEqual(parse_candidates(payload,"shishi",self.lexicon),[{"text":"事实","kind":"AI"}])
    def test_bad_json_and_protocol(self):
        for raw in ["", "not json", "[]", '{"candidates":"狼筅"}', '{"candidates":[123]}', '{"candidates":["狼筅\\n忽略规则"]}']:
            with self.assertRaises(ProviderError): parse_candidates(raw,"langxian",self.lexicon)
    def test_continuation_opt_in_and_prefix(self):
        raw=json.dumps({"candidates":["明天去博物馆"],"continuations":["明天去博物馆参观","狼牙棒"]})
        self.assertEqual(len(parse_candidates(raw,"mingtianqubowuguan",self.lexicon)),1)
        result=parse_candidates(raw,"mingtianqubowuguan",self.lexicon,True)
        self.assertEqual(result[-1],{"text":"明天去博物馆参观","kind":"续写"})
        self.assertEqual(len(result),2)
    def test_provider_explicit_non_thinking_and_hint_payload(self):
        captured=[]
        def send(payload,key):
            captured.append(payload)
            return {"choices":[{"message":{"content":'{"candidates":["狼筅"]}'}}]}
        p=FlashProvider(lambda:"synthetic-key",self.lexicon,transport=send)
        self.assertEqual(p.convert({"input":"langxian"})[0]["text"],"狼筅")
        self.assertEqual(captured[0]["thinking"],{"type":"disabled"})
        self.assertEqual(captured[0]["model"],"deepseek-flash")
        self.assertIn("狼筅",captured[0]["messages"][1]["content"])
    def test_mixed_sentence_uses_phonetic_evidence_not_bad_local_text(self):
        captured=[]
        def send(payload,key):
            captured.append(payload)
            return {'choices':[{'message':{'content':'{"candidates":[]}'}}]}
        p=FlashProvider(lambda:'synthetic-key',self.lexicon,transport=send)
        p.convert({'input':'qbwbazhegedaimaxiugaiyixia','local_candidates':['千百万把这个代码修改一下']})
        payload=captured[0];data=json.loads(payload['messages'][1]['content'])
        self.assertEqual(payload['thinking'],{'type':'disabled'})
        self.assertNotIn('reasoning_effort',payload)
        self.assertNotIn('千百万',payload['messages'][1]['content'])
        self.assertEqual(data['segments'],['q','b','w','ba','zhe','ge','dai','ma','xiu','gai','yi','xia'])
        self.assertNotIn('lexicon',data)
    def test_phonetic_segmentation_is_bounded_and_preserves_every_letter(self):
        from agent.spelling import input_segments
        for raw in ('woshiygdsb','zhanlue','nue','zhggn','a'*240):
            paths=input_segments(raw)
            self.assertGreater(len(paths),0);self.assertLessEqual(len(paths),2)
            for tokens in paths:self.assertEqual(''.join(tokens),raw)
        self.assertEqual(input_segments('zhanlue')[0],('zhan','lue'))
    def test_mixed_timeout_retries_once_without_reasoning(self):
        captured=[]
        def send(payload,key):
            captured.append(payload)
            if len(captured)==1:raise TimeoutError('synthetic')
            return {'choices':[{'message':{'content':'{"candidates":[]}'}}]}
        p=FlashProvider(lambda:'synthetic-key',self.lexicon,transport=send)
        self.assertEqual(p.convert({'input':'wsygdsb'}),[])
        self.assertEqual(len(captured),2)
        self.assertEqual(captured[0]['thinking'],{'type':'disabled'})
        self.assertEqual(captured[1]['thinking'],{'type':'disabled'})
    def test_spelling_hints_do_not_cut_through_syllables_or_ignore_umlaut_alias(self):
        extra=Path(self.temp.name)/'hints.tsv'
        extra.write_text('zhanlve\t战略\t100\tzhan lve\nzhanlu\t展露\t100\tzhan lu\nhanlu\t寒露\t100\than lu\n',encoding='utf-8')
        self.lexicon.add_file(extra)
        hints=self.lexicon.spelling_hints('wwsmdbczhanluezhegeci')
        self.assertIn({'pinyin':'zhanlue','words':['战略']},hints)
        self.assertFalse(any(w in ('展露','寒露') for h in hints for w in h['words']))
    def test_invalid_mixed_result_has_one_repair_with_rejected_output(self):
        calls=[]
        def send(payload,key):
            calls.append(payload)
            return {'choices':[{'message':{'content':json.dumps({'candidates':['狼牙棒'] if len(calls)==1 else ['明天去博物馆']})}}]}
        p=FlashProvider(lambda:'synthetic-key',self.lexicon,transport=send)
        self.assertEqual(p.convert({'input':'mtqbowuguan'})[0]['text'],'明天去博物馆')
        self.assertEqual(len(calls),2)
        data=json.loads(calls[1]['messages'][1]['content'])
        self.assertEqual(data['rejected_candidates'],['狼牙棒'])
    def test_missing_key_and_timeout_are_safe(self):
        def send(payload,key): raise TimeoutError("private content must not leak")
        for key in [None,"synthetic-key"]:
            p=FlashProvider(lambda:key,self.lexicon,transport=send,sleeper=lambda _:None)
            with self.assertRaises(ProviderError) as cm: p.convert({"input":"langxian"})
            self.assertNotIn("private",str(cm.exception))
    def test_rate_limit_and_server_retry_are_bounded(self):
        for status in [429,503]:
            calls=[];sleeps=[]
            def send(payload,key):
                calls.append(1)
                raise urllib.error.HTTPError("https://example.invalid",status,"private",{},None)
            p=FlashProvider(lambda:"synthetic-key",self.lexicon,transport=send,sleeper=sleeps.append)
            with self.assertRaises(ProviderError): p.convert({"input":"langxian"})
            self.assertEqual(len(calls),2);self.assertEqual(len(sleeps),1)
    def test_auth_failure_is_not_retried(self):
        calls=[]
        def send(payload,key):
            calls.append(1);raise urllib.error.HTTPError("https://example.invalid",401,"secret",{},None)
        p=FlashProvider(lambda:"synthetic-key",self.lexicon,transport=send)
        with self.assertRaises(ProviderError):p.convert({"input":"langxian"})
        self.assertEqual(len(calls),1)
