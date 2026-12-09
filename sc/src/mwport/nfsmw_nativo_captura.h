 




#pragma once

#include <functional>

namespace rex::ui {
class Presenter;
}

namespace nfsmw::captura {

 

void Arrancar(std::function<rex::ui::Presenter*()> obtener_presentador);

 
void Parar();

}   
