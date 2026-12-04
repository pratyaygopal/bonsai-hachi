#include "llama.h"
#include "ggml-backend.h"
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <iostream>
#include <iterator>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>
int main(int argc,char **argv) {
    if(argc<3) return 2;
    std::string mode=argv[2];
    bool input=mode.size()>=6 && mode.substr(mode.size()-6)=="-stdin";
    if(input) mode.resize(mode.size()-6);
    if(!input && mode!="text-lines" && argc<4) return 2;
    bool raw=mode=="oracle-ids" || mode=="score-ids";
    if(raw) mode.erase(mode.size()-4);
    bool oracle=mode=="oracle" || mode=="score";
    ggml_backend_load_all();
    llama_backend_init();
    auto p=llama_model_default_params();
    p.vocab_only=!oracle; p.n_gpu_layers=0; p.use_extra_bufts=false;
    auto *model=llama_model_load_from_file(argv[1],p);
    if(!model) return 1;
    auto *v=llama_model_get_vocab(model);
    if(mode=="text-lines") {
        // Hex framing keeps line breaks and partial UTF-8 token pieces intact.
        std::string line;
        while(std::getline(std::cin,line)) {
            std::istringstream ids(line);
            int id;
            while(ids>>id) {
                if(id<0 || id>=llama_vocab_n_tokens(v)) return 2;
                char piece[1024];
                int n=llama_token_to_piece(v,id,piece,sizeof piece,0,false);
                if(n<0) return 1;
                for(int i=0;i<n;i++) printf("%02x",(unsigned char)piece[i]);
            }
            puts("");fflush(stdout);
        }
        return 0;
    }
    if(mode=="text") {
        for(int i=3;i<argc;i++) {
            int id=std::stoi(argv[i]);
            char str[1024]; int n=llama_token_to_piece(v,id,str,sizeof str,0,false);
            if(n<0) return 1;
            fwrite(str,1,n,stdout);
        }
        return 0;
    }
    std::string data;
    if(input) data.assign(std::istreambuf_iterator<char>(std::cin),std::istreambuf_iterator<char>());
    const char *prompt=input ? data.c_str() : argv[3];
    int next_arg=input ? 3 : 4;
    std::vector<llama_token> t;
    if(raw) {
        std::istringstream in(prompt);
        llama_token id;
        while(in>>id) {
            if(id<0 || id>=llama_vocab_n_tokens(v)) return 2;
            t.push_back(id);
        }
        if(!in.eof() || t.empty() || t.size()>llama_model_n_ctx_train(model)) return 2;
    } else {
        t.resize(strlen(prompt)+16);
        int n=llama_tokenize(v,prompt,strlen(prompt),t.data(),t.size(),true,true);
        if(n<=0) return 2;
        t.resize(n);
    }
    if(mode=="ids") {
        for(int id:t) printf("%d ",id);
    } else if(oracle && argc>next_arg) {
        auto c=llama_context_default_params();
        int steps=mode=="score" ? argc-next_arg : std::stoi(argv[next_arg]);
        if(steps<1 || t.size()+steps-1>llama_model_n_ctx_train(model)) return 2;
        c.n_ctx=std::max<size_t>(256,t.size()+steps-1);c.n_batch=c.n_ubatch=256;c.n_threads=c.n_threads_batch=4;
        auto *ctx=llama_init_from_model(model,c);
        if (!ctx) return 1;
        for(int i=0;i<steps;i++) {
            for(size_t off=0;off<t.size();off+=c.n_batch) {
                auto n=std::min<size_t>(c.n_batch,t.size()-off);
                if(llama_decode(ctx,llama_batch_get_one(t.data()+off,n))) return 1;
            }
            const float *logits=llama_get_logits_ith(ctx,-1);
            int best=0;
            for(int j=1;j<llama_vocab_n_tokens(v);j++) if(logits[j]>logits[best]) best=j;
            int chosen=mode=="score" ? std::stoi(argv[next_arg+i]) : best;
            if(chosen<0 || chosen>=llama_vocab_n_tokens(v)) return 2;
            if(mode=="score") {
                int rank=1;
                for(int j=0;j<llama_vocab_n_tokens(v);j++) rank+=logits[j]>logits[chosen];
                printf("%d %d %d %.8f\n",chosen,best,rank,logits[best]-logits[chosen]);
            } else printf("%d ",best);
            if(llama_vocab_is_eog(v,chosen)) break;
            t.assign(1,chosen);
        }
        llama_free(ctx);
    } else return 2;
    puts("");
    llama_model_free(model);
    llama_backend_free();
}
