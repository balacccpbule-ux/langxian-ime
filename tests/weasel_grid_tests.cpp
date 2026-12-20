#include "../vendor/weasel/WeaselUI/stdafx.h"
#include "../vendor/weasel/WeaselUI/HorizontalLayout.h"
#include <iostream>
CAppModule _Module;
bool memoryPopupShown=false;
void CALLBACK CloseMemoryPopup(HWND hwnd,UINT,UINT_PTR id,DWORD){
  GUITHREADINFO info{sizeof(info)};GetGUIThreadInfo(GetCurrentThreadId(),&info);
  memoryPopupShown=(info.flags&GUI_POPUPMENUMODE)!=0;
  KillTimer(hwnd,id);EndMenu();
}
int main(){
  auto desktopName=L"LangXianGridTest-"+std::to_wstring(GetCurrentProcessId());
  auto desktop=CreateDesktopW(desktopName.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
  if(!desktop||!SetThreadDesktop(desktop))return 2;
  _Module.Init(nullptr,GetModuleHandle(nullptr));
  CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
  Gdiplus::GdiplusStartupInput startup;ULONG_PTR token=0;Gdiplus::GdiplusStartup(&token,&startup,nullptr);
  int failures=0;
  for(UINT dpi:{96,144,192}){
    weasel::UIStyle style;style.font_face=style.label_font_face=style.comment_font_face=L"Microsoft YaHei UI";
    style.font_point=14;style.label_font_point=11;style.comment_font_point=10;
    style.layout_type=weasel::UIStyle::LAYOUT_HORIZONTAL;style.max_width=720;style.min_width=420;
    style.margin_x=10;style.margin_y=8;style.candidate_spacing=12;style.hilite_spacing=5;
    style.spacing=8;style.hilite_padding_x=style.hilite_padding_y=4;
    style.comment_text_color=style.hilited_comment_text_color=0xff555555;
    style.inline_preedit=false;
    auto dwr=std::make_shared<weasel::DirectWriteResources>(style,dpi);
    for(int variant:{0,1,2}){
      bool longText=variant!=0;
      weasel::Context ctx;ctx.preedit.str=longText?L"woxiwangzhegeshurufakeyizhunqueilijiejuzi":L"zhuhuihua";
      weasel::TextAttribute highlight;highlight.type=weasel::HIGHLIGHTED;
      highlight.range.start=0;highlight.range.end=static_cast<int>(ctx.preedit.str.size());
      ctx.preedit.attributes.push_back(highlight);
      if(longText)ctx.aux.str=L"我希望这个输入法可以准确理解句子";
      for(int i=0;i<6;++i){ctx.cinfo.candies.emplace_back(longText?L"我希望这个输入法可以准确理解句子":L"主会话");ctx.cinfo.comments.emplace_back(i==5?L"AI":L"");ctx.cinfo.labels.emplace_back(std::to_wstring(i+1));}
      if(variant==2){
        ctx.preedit.str=L"z m zhi zuo chu zui hao wan d d o i";
        ctx.cinfo.candies[0].str=L"中拇指做出最好万吨东欧";
        ctx.cinfo.comments[0].str=L"zhong mu zhi zuo chu zui hao wan dun dong ou";
        ctx.cinfo.comments[1].str=std::wstring(400,L'x');
      }
      weasel::Status status;status.schema_id=L"langxian";status.composing=true;
      weasel::HorizontalLayout layout(style,ctx,status,dwr);
      HDC dc=CreateCompatibleDC(nullptr);
      try {layout.DoLayout(dc,dwr);}catch(const std::exception&){DeleteDC(dc);std::cout<<"long_preview_range_exception\n";++failures;continue;}
      DeleteDC(dc);
      bool valid=layout.GetCandidateRect(0).top==layout.GetCandidateRect(2).top&&
        layout.GetCandidateRect(3).top==layout.GetCandidateRect(5).top&&
        layout.GetCandidateRect(0).bottom<layout.GetCandidateRect(3).top;
      for(int i=0;i<6;++i){auto r=layout.GetCandidateRect(i);valid=valid&&r.Width()>0&&r.Height()>0;
        if(i%3)valid=valid&&layout.GetCandidateRect(i-1).right<r.left;
        valid=valid&&r.right<=layout.GetContentSize().cx;
        if(variant==2){
          auto text=layout.GetCandidateTextRect(i),comment=layout.GetCandidateCommentRect(i);
          const int lineLimit=static_cast<int>(dwr->pTextFormat->GetFontSize()*2);
          // Trimming may leave less than one glyph unused in its width budget.
          const int bodyMinimum=r.Width()/2-static_cast<int>(dwr->pTextFormat->GetFontSize());
          if(r.Height()>lineLimit||text.left<r.left||text.right>r.right||comment.right>r.right||(i==0&&text.Width()<bodyMinimum))
            std::cout<<"cell="<<i<<" bounds="<<r.left<<','<<r.right<<" height="<<r.Height()<<" limit="<<lineLimit<<" text="<<text.left<<','<<text.right<<" comment="<<comment.left<<','<<comment.right<<'\n';
          valid=valid&&r.Height()<=lineLimit&&text.left>=r.left&&text.right<=r.right&&comment.right<=r.right;
          if(i==0)valid=valid&&text.Width()>=bodyMinimum;
          if(i<2)valid=valid&&comment.Width()>0&&comment.Width()<=r.Width()/3&&comment.left>=text.right;
        }
      }
      std::cout<<"grid_dpi="<<dpi<<" variant="<<variant<<" valid="<<valid<<'\n';if(!valid)++failures;
    }
  }
  {
    weasel::UI ui;auto& style=ui.style();style.font_face=style.label_font_face=style.comment_font_face=L"Microsoft YaHei UI";
    style.layout_type=weasel::UIStyle::LAYOUT_HORIZONTAL;style.font_point=14;style.label_font_point=11;style.comment_font_point=10;
    style.max_width=720;style.candidate_abbreviate_length=10;style.margin_x=10;style.margin_y=8;style.spacing=8;
    style.comment_text_color=style.hilited_comment_text_color=0xff555555;
    ui.Create(nullptr);ui.Show();weasel::Status status;status.schema_id=L"langxian";status.composing=true;
    try {
      for(int n=0;n<300;++n){
        weasel::Context ctx;ctx.preedit.str=std::wstring(32+n%200,L'a');
        ctx.preedit.attributes.emplace_back(n%2?5:-100,n%3?static_cast<int>(ctx.preedit.str.size()):10000,weasel::HIGHLIGHTED);
        for(int i=0;i<6;++i){ctx.cinfo.candies.emplace_back(std::wstring(10+n%120,L'文')+L"\U00020000");ctx.cinfo.labels.emplace_back(std::to_wstring(i+1));ctx.cinfo.comments.emplace_back(i==5?L"AI":L"");}
        if(n%2)ctx.cinfo.comments[0].str=std::wstring(400,L'x');
        ctx.cinfo.highlighted=n%6;ui.Update(ctx,status);RECT position{30+n%20,30+n%30,36+n%20,50+n%30};ui.UpdateInputPosition(position);
        MSG msg;while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}
        const auto& shown=ui.ctx().cinfo.candies[0].str;
        if(shown.size()<2||shown[shown.size()-2]!=0xd840||shown.back()!=0xdc00)throw std::runtime_error("broken surrogate");
        if(ui.ctx().aux.str!=L"AI 推荐 · "+ctx.cinfo.candies[5].str+L"  [Tab / 6 选用]")throw std::runtime_error("AI preview lost full sentence or selection shortcut");
      }
      std::cout<<"real_window_long_preview_paint_300_cycles=1\n";
      weasel::Context plain;plain.preedit.str=L"zmzhizuochuzuihaowanddoi";
      plain.cinfo.candies.emplace_back(L"中拇指做出最好万吨东欧");plain.cinfo.labels.emplace_back(L"1");plain.cinfo.comments.emplace_back(L"");
      ui.Update(plain,status);
      if(ui.ctx().aux.str!=plain.cinfo.candies[0].str||plain.cinfo.candies[0].str!=L"中拇指做出最好万吨东欧")throw std::runtime_error("full local preview lost");
      std::cout<<"local_full_preview_keeps_original_sentence=1\n";
      HWND panel=nullptr;
      EnumThreadWindows(GetCurrentThreadId(),[](HWND window,LPARAM output)->BOOL{
        RECT rect{};GetWindowRect(window,&rect);
        if(IsWindowVisible(window)&&(GetWindowLongPtrW(window,GWL_EXSTYLE)&WS_EX_NOACTIVATE)&&rect.right-rect.left>200){*reinterpret_cast<HWND*>(output)=window;return FALSE;}return TRUE;
      },reinterpret_cast<LPARAM>(&panel));
      size_t requested=999;ui.memoryMenu()=[&](size_t index){requested=index;return [](int){};};
      auto hitResources=std::make_shared<weasel::DirectWriteResources>(ui.style(),96);
      weasel::HorizontalLayout hitLayout(ui.style(),ui.ctx(),ui.status(),hitResources);
      HDC dc=CreateCompatibleDC(nullptr);hitLayout.DoLayout(dc,hitResources);DeleteDC(dc);
      auto rect=hitLayout.GetCandidateRect(0);auto point=rect.CenterPoint();
      if(panel){
        SetTimer(panel,9191,100,CloseMemoryPopup);
        SendMessageW(panel,WM_RBUTTONUP,0,MAKELPARAM(point.x,point.y));KillTimer(panel,9191);
      }
      bool menuValid=panel&&requested==0&&memoryPopupShown&&SendMessageW(panel,WM_MOUSEACTIVATE,0,0)==MA_NOACTIVATE;
      std::cout<<"candidate_right_click_opens_nonactivating_memory_popup="<<menuValid<<'\n';if(!menuValid)++failures;
    }catch(const std::exception&){++failures;std::cout<<"real_window_long_preview_paint_300_cycles=0\n";}
    ui.Destroy();
  }
  Gdiplus::GdiplusShutdown(token);CoUninitialize();_Module.Term();return failures?1:0;
}
